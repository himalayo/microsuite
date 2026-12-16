#!/usr/bin/env python3
"""The hotel's typed API, from its .proto files: run by scripts/gen_protos.sh, after nanopb's generator.

For each module (hotel/<dir>/<module>.proto, package hotel.<module>), <module>.api.hpp and <module>.api.cpp next to it:
  - every message but the envelopes (Request, Answer, Event) as a plain C++ struct, in hotel::api::<module>: std::string,
    std::vector, std::optional for a proto3 optional field and for each member of a oneof (one of them set), enums as enum class;
    every member has a default, so a designated initializer names only what it sets;
  - to_pb and from_pb, between each struct and its nanopb form;
  - Api, the module's service: one method per rpc, taking its request and a Then<answer> (typed.hpp), and on_<event> for each
    event the module sends (the client's Event handlers, set before anything is sent);
  - CallOf<request> for each call (api.hpp), so grants name calls by their requests.
And hotel/api/client.hpp and client.cpp: Client, a Local (local.hpp) with each module's Api, by api.proto's Request's field names.

  gen_api.py DESCRIPTOR_SET OUT_DIR

The descriptor set is protoc's, with --include_imports and --include_source_info: the comments in the .proto files are carried into
the headers.
"""
import sys
from collections import OrderedDict

from google.protobuf import descriptor_pb2

F = descriptor_pb2.FieldDescriptorProto
ENVELOPES = {"Request", "Answer", "Event"}
HEADER_NOTE = "// Written by scripts/gen_protos.sh (scripts/gen_api.py) from {proto}: change the .proto, not this.\n"

CPP_KEYWORDS = {
    "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char", "class", "concept", "const", "consteval",
    "constexpr", "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete", "do",
    "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if",
    "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "nullptr", "operator", "or", "private", "protected",
    "public", "register", "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static", "static_assert",
    "static_cast", "struct", "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename",
    "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor",
}
SCALARS = {
    F.TYPE_INT32: "int32_t", F.TYPE_SINT32: "int32_t", F.TYPE_SFIXED32: "int32_t",
    F.TYPE_UINT32: "uint32_t", F.TYPE_FIXED32: "uint32_t",
    F.TYPE_INT64: "int64_t", F.TYPE_SINT64: "int64_t", F.TYPE_SFIXED64: "int64_t",
    F.TYPE_UINT64: "uint64_t", F.TYPE_FIXED64: "uint64_t",
    F.TYPE_BOOL: "bool", F.TYPE_DOUBLE: "double", F.TYPE_FLOAT: "float",
}


def die(msg):
    sys.exit(f"gen_api.py: {msg}")


def member(name):
    if name in CPP_KEYWORDS:
        die(f"field {name}: a C++ keyword")
    return name


def camel(snake):
    return "".join(w.capitalize() for w in snake.split("_"))


class Comments:
    """Leading comments by descriptor path."""

    def __init__(self, fd):
        self.by_path = {}
        for loc in fd.source_code_info.location:
            text = loc.leading_comments or loc.trailing_comments
            if text.strip():
                self.by_path[tuple(loc.path)] = text

    def lines(self, path, indent=""):
        text = self.by_path.get(tuple(path))
        if not text:
            return []
        out = []
        for line in text.strip("\n").split("\n"):
            line = line[1:] if line.startswith(" ") else line
            out.append(f"{indent}// {line}".rstrip())
        return out


class Types:
    """Every message and enum of every file, by full name (.hotel.users.User)."""

    def __init__(self, fds):
        self.messages = {}  # full name -> (file, DescriptorProto, path, C name, C++ name relative to its package's namespace)
        self.enums = {}  # full name -> (file, EnumDescriptorProto, C name, C++ name relative)
        for fd in fds.file:
            self._walk(fd, f".{fd.package}", fd.package.replace(".", "_"), "", fd.message_type, [4])
            for i, e in enumerate(fd.enum_type):
                self.enums[f".{fd.package}.{e.name}"] = (fd, e, f"{fd.package.replace('.', '_')}_{e.name}", e.name)

    def _walk(self, fd, prefix, cprefix, cppprefix, messages, path):
        for i, m in enumerate(messages):
            full, cname, cppname = f"{prefix}.{m.name}", f"{cprefix}_{m.name}", f"{cppprefix}{m.name}"
            self.messages[full] = (fd, m, path + [i], cname, cppname)
            for e in m.enum_type:
                self.enums[f"{full}.{e.name}"] = (fd, e, f"{cname}_{e.name}", f"{cppname}::{e.name}")
            if m.nested_type:
                die(f"{full}: nested messages are not written (only nested enums)")


def module_of(package):
    return package.split(".")[-1]


def cpp_ns(package):
    return f"::hotel::api::{module_of(package)}"


class Module:
    def __init__(self, fd, types, api_fields):
        self.fd = fd
        self.types = types
        self.package = fd.package
        self.name = module_of(fd.package)
        self.cpre = fd.package.replace(".", "_")
        self.comments = Comments(fd)
        self.api_field = api_fields.get(f".{fd.package}.Request")
        if not self.api_field:
            die(f"{fd.name}: its Request is not in api.proto's Request")
        self.msgs = {m.name: m for m in fd.message_type}
        for env in ENVELOPES:
            if env not in self.msgs:
                die(f"{fd.name}: no {env} message")
        if len(fd.service) != 1 or fd.service[0].name != "Api":
            die(f"{fd.name}: one service, named Api, with every call of Request")
        self.service = fd.service[0]
        self.calls = self._calls()
        self.events = self._events()

    # ---- the service, checked against Request and Answer ----
    def _calls(self):
        req = self.msgs["Request"]
        ans = self.msgs["Answer"]
        by_type = OrderedDict()
        for f in req.field:
            if f.type != F.TYPE_MESSAGE or not f.HasField("oneof_index"):
                die(f"{self.fd.name}: Request.{f.name}: every call a message, in Request's oneof")
            if f.type_name in by_type:
                die(f"{self.fd.name}: {f.type_name} is the request of two calls: CallOf names a call by its request")
            by_type[f.type_name] = f
        answers = {}
        for f in ans.field:
            answers.setdefault(f.type_name, f)
        rpcs = {}
        for i, m in enumerate(self.service.method):
            if m.input_type not in by_type:
                die(f"{self.fd.name}: rpc {m.name}: {m.input_type} is no call of Request")
            call = by_type[m.input_type]
            if camel(call.name) != m.name:
                die(f"{self.fd.name}: rpc {m.name}: its call in Request is {call.name}, so the rpc is {camel(call.name)}")
            done = m.output_type == f".{self.package}.Done"
            if not done and m.output_type not in answers:
                die(f"{self.fd.name}: rpc {m.name}: {m.output_type} is no result of Answer")
            rpcs[m.input_type] = (m, i, call, None if done else answers[m.output_type])
        missing = [f.name for t, f in by_type.items() if t not in rpcs]
        if missing:
            die(f"{self.fd.name}: calls of Request with no rpc in service Api: {', '.join(missing)}")
        return [rpcs[t] for t in by_type]  # in Request's order

    def _events(self):
        out = []
        for f in self.msgs["Event"].field:
            if f.type != F.TYPE_MESSAGE:
                die(f"{self.fd.name}: Event.{f.name}: a message")
            if self.types.messages[f.type_name][1].field:  # Nothing: no event
                out.append(f)
        return out

    # ---- C++ names ----
    def cpp_type(self, f):
        """The C++ type of one value of the field (not its repetition or optionality)."""
        if f.type in SCALARS:
            return SCALARS[f.type]
        if f.type == F.TYPE_STRING:
            return "std::string"
        if f.type == F.TYPE_ENUM:
            fd, _, _, rel = self.types.enums[f.type_name]
            return rel if fd.package == self.package else f"{cpp_ns(fd.package)}::{rel}"
        if f.type == F.TYPE_MESSAGE:
            fd, _, _, _, rel = self.types.messages[f.type_name]
            return rel if fd.package == self.package else f"{cpp_ns(fd.package)}::{rel}"
        die(f"{self.fd.name}: field {f.name}: type {F.Type.Name(f.type)} is not written")

    def c_enum(self, f):
        return self.types.enums[f.type_name][2]

    def c_message(self, f):
        return self.types.messages[f.type_name][3]

    # ---- messages: the order each is defined in (what one holds, before it) ----
    def structs(self):
        own = [m for m in self.fd.message_type if m.name not in ENVELOPES]
        names = {m.name for m in own}
        done, order = set(), []

        def visit(m, stack):
            if m.name in done:
                return
            if m.name in stack:
                die(f"{self.fd.name}: {m.name} holds itself")
            for f in m.field:
                if f.type == F.TYPE_MESSAGE:
                    dep = f.type_name.split(".")[-1]
                    if f.type_name == f".{self.package}.{dep}" and dep in names:
                        visit(self.msgs[dep], stack | {m.name})
            done.add(m.name)
            order.append(m)

        for m in own:
            visit(m, set())
        return order

    def path_of(self, m):
        return self.types.messages[f".{self.package}.{m.name}"][2]

    # ---- one field's kind ----
    @staticmethod
    def kind(m, f):
        if f.label == F.LABEL_REPEATED:
            return "repeated"
        if f.HasField("oneof_index"):
            return "optional" if f.proto3_optional else "oneof"
        return "plain"

    def default(self, f, t):
        if f.type in SCALARS:
            return "false" if f.type == F.TYPE_BOOL else "0"
        if f.type == F.TYPE_ENUM:
            return f"{t}{{}}"
        return "{}"

    # ---- the header ----
    def header(self):
        out = [HEADER_NOTE.format(proto=self.fd.name)]
        out += self.comments.lines([12]) or []
        out += [
            "#pragma once", "",
            "#include <cstdint>", "#include <functional>", "#include <optional>", "#include <string>", "#include <vector>", "",
            '#include "hotel/api/api.hpp"', '#include "hotel/api/typed.hpp"',
            f'#include "{self.fd.name[:-len(".proto")]}.pb.h"',
        ]
        for dep in self.fd.dependency:
            if dep.startswith("hotel/"):
                out.append(f'#include "{dep[:-len(".proto")]}.api.hpp"')
        out += ["", f"namespace hotel::api::{self.name} {{", ""]
        for i, e in enumerate(self.fd.enum_type):
            out += self.comments.lines([5, i])
            out += self.enum(e, self.cpre + "_" + e.name, "")
            out.append("")
        for m in self.structs():
            path = self.path_of(m)
            out += self.comments.lines(path)
            if not m.field and not m.enum_type:
                out += [f"struct {m.name} {{}};", ""]
                continue
            out.append(f"struct {m.name} {{")
            for j, e in enumerate(m.enum_type):
                out += self.comments.lines(path + [4, j], "    ")
                out += self.enum(e, f"{self.cpre}_{m.name}_{e.name}", "    ")
            oneof_names = [o.name for o in m.oneof_decl]
            last_oneof = None
            for j, f in enumerate(m.field):
                k = self.kind(m, f)
                t = self.cpp_type(f).removeprefix(f"{m.name}::")
                if k == "oneof" and last_oneof != f.oneof_index:
                    out.append(f"    // {oneof_names[f.oneof_index]}: one of these")
                last_oneof = f.oneof_index if k == "oneof" else None
                comment = self.comments.by_path.get(tuple(path + [2, j]))
                tail = ""
                if comment and "\n" not in comment.strip():
                    tail = f"  // {comment.strip()}"
                elif comment:
                    out += self.comments.lines(path + [2, j], "    ")
                if k == "repeated":
                    out.append(f"    std::vector<{t}> {member(f.name)} = {{}};{tail}")
                elif k in ("optional", "oneof"):
                    out.append(f"    std::optional<{t}> {member(f.name)} = std::nullopt;{tail}")
                else:
                    out.append(f"    {t} {member(f.name)} = {self.default(f, t)};{tail}")
            out.append("};")
            out.append("")
        out.append("// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.")
        for m in self.structs():
            c = f"{self.cpre}_{m.name}"
            out.append(f"void to_pb(const {m.name}& m, {c}& p, Arena& arena);")
            out.append(f"{m.name} from_pb(const {c}& p);")
        out.append("")
        out += self.service_class()
        if self.events:
            out.append("")
            out.append("// The module's events, from the hotel: to every client that subscribed to the module, or to one.")
            for f in self.events:
                t = self.cpp_type(f)
                out.append(f"void publish(::hotel::api::Api& api, const {t}& event);")
                out.append(f"void send(::hotel::api::Api& api, ClientId to, const {t}& event);")
        out += ["", f"}}  // namespace hotel::api::{self.name}", "", "namespace hotel::api {", ""]
        for m, i, call, answer in self.calls:
            req = self.cpp_type_of_message(m.input_type)
            out.append(f"template <>")
            out.append(f"struct CallOf<{self.name}::{req}> {{")
            out.append(f"    static constexpr uint32_t module = hotel_api_Request_{self.api_field.name}_tag;")
            out.append(f"    static constexpr uint32_t call = {self.cpre}_Request_{call.name}_tag;")
            out.append("};")
        out += ["", "}  // namespace hotel::api", ""]
        out += self.server_header()
        return "\n".join(out)

    def server_ns(self):
        return f"hotel::{self.name}_api"

    def server_header(self):
        ns = f"::hotel::api::{self.name}"
        out = [
            "namespace hotel {", "struct Hotel;", "}", "",
            f"namespace {self.server_ns()} {{", "",
            f"// What the hotel serves (hotel/{self.fd.name.split('/')[1]}/api.cpp defines each), on the game thread: the request, and where its",
            "// answer goes (once, now or later).",
        ]
        for m, i, call, answer in self.calls:
            req = self.cpp_type_of_message(m.input_type)
            res = "Done" if answer is None else self.cpp_type_of_message(m.output_type)
            out.append(f"void {member(call.name)}(Hotel& h, const {ns}::{req}& request, api::Answer<{ns}::{res}> answer);")
        out += [
            "",
            "// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.",
            f"void serve(Hotel& h, const api::Reply& reply, const {self.cpre}_Request& request);",
            "",
            f"}}  // namespace {self.server_ns()}",
            "",
        ]
        return out

    def cpp_type_of_message(self, full):
        return self.types.messages[full][4]

    def enum(self, e, cname, indent):
        out = [f"{indent}enum class {e.name} : int32_t {{"]
        for v in e.value:
            out.append(f"{indent}    {v.name} = {cname}_{v.name},")
        out.append(f"{indent}}};")
        return out

    def service_class(self):
        sp = [6, 0]
        out = self.comments.lines(sp) or [f"// The {self.name} module's calls."]
        out += [
            "class Api {",
            "public:",
            f"    static constexpr uint32_t MODULE = hotel_api_Request_{self.api_field.name}_tag;  // Grants::module<Api>()",
            "",
            "    explicit Api(Local& local) : local_(local) {}",
            "",
            "    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is",
            "    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.",
            "",
        ]
        for m, i, call, answer in self.calls:
            req_full = m.input_type
            req = self.cpp_type_of_message(req_full)
            res = "Done" if answer is None else self.cpp_type_of_message(m.output_type)
            doc = self.comments.lines(self.types.messages[req_full][2], "    ")
            out += doc
            out.append(f"    bool {member(call.name)}(const {req}& request, Then<{res}> then = {{}}) const;")
        out.append("")
        out.append("    // From now on, this module's events (those sent to every client that subscribed; some come unasked).")
        out.append("    bool subscribe() const { return local_.subscribe({hotel_api_Event_" + self.api_field.name + "_tag}); }")
        for f in self.events:
            t = self.cpp_type(f)
            out += self.comments.lines(self.types.messages[f.type_name][2], "    ")
            out.append(f"    void on_{f.name}(std::function<void(const {t}&)> f) {{ on_{f.name}_ = std::move(f); }}")
        out += [
            "",
            "    // An event of this module, to its handler (Client calls it).",
            f"    void dispatch(const {self.cpre}_Event& event) const;",
            "",
            "private:",
            "    Local& local_;",
        ]
        for f in self.events:
            out.append(f"    std::function<void(const {self.cpp_type(f)}&)> on_{f.name}_;")
        out.append("};")
        return out

    # ---- conversions and calls ----
    def source(self):
        base = self.fd.name[: -len(".proto")]
        out = [HEADER_NOTE.format(proto=self.fd.name), f'#include "{base}.api.hpp"', "", f"namespace hotel::api::{self.name} {{", ""]
        for m in self.structs():
            out += self.to_pb(m) + [""] + self.from_pb(m) + [""]
        for m, i, call, answer in self.calls:
            out += self.call_source(m, call, answer) + [""]
        out.append(f"void Api::dispatch(const {self.cpre}_Event& event) const {{")
        if self.events:
            out.append("    switch (event.which_event) {")
            for f in self.events:
                out.append(f"        case {self.cpre}_Event_{f.name}_tag:")
                out.append(f"            if (on_{f.name}_) on_{f.name}_(from_pb(event.event.{f.name}));")
                out.append("            return;")
            out += ["        default: return;", "    }"]
        else:
            out.append("    (void)event;  // it sends none yet")
        out.append("}")
        for f in self.events:
            t = self.cpp_type(f)
            out += [
                "",
                f"namespace {{",
                f"hotel_api_Event event_of(const {t}& event, Arena& arena) {{",
                "    hotel_api_Event e = hotel_api_Event_init_zero;",
                f"    e.which_module = hotel_api_Event_{self.api_field.name}_tag;",
                f"    e.module.{self.api_field.name}.which_event = {self.cpre}_Event_{f.name}_tag;",
                f"    to_pb(event, e.module.{self.api_field.name}.event.{f.name}, arena);",
                "    return e;",
                "}",
                "}  // namespace",
                "",
                f"void publish(::hotel::api::Api& api, const {t}& event) {{",
                "    Arena arena;",
                "    api.publish(event_of(event, arena));",
                "}",
                "",
                f"void send(::hotel::api::Api& api, ClientId to, const {t}& event) {{",
                "    Arena arena;",
                "    api.send(to, event_of(event, arena));",
                "}",
            ]
        out += ["", f"}}  // namespace hotel::api::{self.name}", ""]
        out += self.server_source()
        return "\n".join(out)

    def server_source(self):
        a = self.api_field.name
        ns = f"::hotel::api::{self.name}"
        out = [f"namespace {self.server_ns()} {{", "", "namespace {", ""]
        puts = OrderedDict()
        for m, i, call, answer in self.calls:
            if answer is not None:
                puts[answer.name] = (self.cpp_type_of_message(m.output_type), answer)
        for name, (t, answer) in puts.items():
            out += [
                f"void put_{name}(const {ns}::{t}& value, hotel_api_Answer& a, api::Arena& arena) {{",
                f"    a.which_module = hotel_api_Answer_{a}_tag;",
                f"    a.module.{a}.which_result = {self.cpre}_Answer_{name}_tag;",
                f"    to_pb(value, a.module.{a}.result.{name}, arena);",
                "}",
                "",
            ]
        out += ["}  // namespace", "", f"void serve(Hotel& h, const api::Reply& reply, const {self.cpre}_Request& request) {{",
                "    switch (request.which_call) {"]
        for m, i, call, answer in self.calls:
            res = "Done" if answer is None else self.cpp_type_of_message(m.output_type)
            put = "nullptr" if answer is None else f"put_{answer.name}"
            out.append(f"        case {self.cpre}_Request_{call.name}_tag:")
            out.append(f"            return {member(call.name)}(h, {ns}::from_pb(request.call.{call.name}), api::Answer<{ns}::{res}>(reply, {put}));")
        out += ["        default: return reply.status(hotel_api_Status_BAD_REQUEST);", "    }", "}", "",
                f"}}  // namespace {self.server_ns()}", ""]
        return out

    def to_pb(self, m):
        c = f"{self.cpre}_{m.name}"
        body = []
        oneofs = OrderedDict()
        for f in m.field:
            k = self.kind(m, f)
            if k == "oneof":
                oneofs.setdefault(f.oneof_index, []).append(f)
                continue
            n = f.name
            if k == "plain":
                if f.type == F.TYPE_MESSAGE:
                    body += [f"    p.has_{n} = true;", f"    to_pb(m.{n}, p.{n}, arena);"]
                else:
                    body.append(f"    p.{n} = {self.enc(f, f'm.{n}')};")
            elif k == "optional":
                if f.type == F.TYPE_STRING:
                    body.append(f"    if (m.{n}) p.{n} = pb::str(*m.{n});")
                elif f.type == F.TYPE_MESSAGE:
                    body.append(f"    if (m.{n}) {{")
                    body += [f"        p.has_{n} = true;", f"        to_pb(*m.{n}, p.{n}, arena);", "    }"]
                else:
                    body.append(f"    if (m.{n}) {{")
                    body += [f"        p.has_{n} = true;", f"        p.{n} = {self.enc(f, f'*m.{n}')};", "    }"]
            else:  # repeated
                body.append(f"    p.{n}_count = pb_size_t(m.{n}.size());")
                body.append(f"    p.{n} = arena.array<{self.c_elem(f)}>(m.{n}.size());")
                body.append(f"    for (size_t i = 0; i < m.{n}.size(); i++)")
                if f.type == F.TYPE_MESSAGE:
                    body.append(f"        to_pb(m.{n}[i], p.{n}[i], arena);")
                else:
                    body.append(f"        p.{n}[i] = {self.enc(f, f'm.{n}[i]')};")
        for idx, fields in oneofs.items():
            o = m.oneof_decl[idx].name
            for j, f in enumerate(fields):
                body.append(f"    if (m.{f.name}) {{" if j == 0 else f"    }} else if (m.{f.name}) {{")
                body.append(f"        p.which_{o} = {c}_{f.name}_tag;")
                if f.type == F.TYPE_MESSAGE:
                    body.append(f"        to_pb(*m.{f.name}, p.{o}.{f.name}, arena);")
                else:
                    body.append(f"        p.{o}.{f.name} = {self.enc(f, f'*m.{f.name}')};")
            body.append("    }")
        uses_arena = any("arena" in line for line in body)
        sig = f"void to_pb(const {m.name}& m, {c}& p, Arena& arena) {{"
        if not body:
            return [sig, "    (void)m;", "    (void)p;", "    (void)arena;", "}"]
        return [sig] + ([] if uses_arena else ["    (void)arena;"]) + body + ["}"]

    def c_elem(self, f):
        if f.type == F.TYPE_STRING:
            return "char*"
        if f.type == F.TYPE_MESSAGE:
            return self.c_message(f)
        if f.type == F.TYPE_ENUM:
            return self.c_enum(f)
        return SCALARS[f.type]

    def enc(self, f, expr):
        if f.type == F.TYPE_STRING:
            return f"pb::str({expr})"
        if f.type == F.TYPE_ENUM:
            return f"{self.c_enum(f)}({expr})"
        return expr

    def dec(self, f, expr):
        if f.type == F.TYPE_STRING:
            return f"pb::str({expr})"
        if f.type == F.TYPE_ENUM:
            return f"{self.cpp_type(f)}({expr})"
        if f.type == F.TYPE_MESSAGE:
            return f"from_pb({expr})"
        return expr

    def from_pb(self, m):
        c = f"{self.cpre}_{m.name}"
        body = [f"    {m.name} m;"]
        oneofs = OrderedDict()
        for f in m.field:
            k = self.kind(m, f)
            n = f.name
            if k == "oneof":
                oneofs.setdefault(f.oneof_index, []).append(f)
            elif k == "plain":
                if f.type == F.TYPE_MESSAGE:
                    body.append(f"    if (p.has_{n}) m.{n} = from_pb(p.{n});")
                else:
                    body.append(f"    m.{n} = {self.dec(f, f'p.{n}')};")
            elif k == "optional":
                if f.type == F.TYPE_STRING:
                    body.append(f"    if (p.{n}) m.{n} = pb::str(p.{n});")
                else:
                    body.append(f"    if (p.has_{n}) m.{n} = {self.dec(f, f'p.{n}')};")
            else:
                body.append(f"    m.{n}.reserve(p.{n}_count);")
                body.append(f"    for (pb_size_t i = 0; i < p.{n}_count; i++) m.{n}.push_back({self.dec(f, f'p.{n}[i]')});")
        for idx, fields in oneofs.items():
            o = m.oneof_decl[idx].name
            body.append(f"    switch (p.which_{o}) {{")
            for f in fields:
                body.append(f"        case {c}_{f.name}_tag: m.{f.name} = {self.dec(f, f'p.{o}.{f.name}')}; break;")
            body += ["        default: break;", "    }"]
        if not m.field:
            body.insert(0, "    (void)p;")
        return [f"{m.name} from_pb(const {c}& p) {{"] + body + ["    return m;", "}"]

    def call_source(self, m, call, answer):
        req = self.cpp_type_of_message(m.input_type)
        res = "Done" if answer is None else self.cpp_type_of_message(m.output_type)
        a = self.api_field.name
        out = [
            f"bool Api::{member(call.name)}(const {req}& request, Then<{res}> then) const {{",
            "    Arena arena;",
            "    hotel_api_Request r = hotel_api_Request_init_zero;",
            f"    r.which_module = hotel_api_Request_{a}_tag;",
            f"    r.module.{a}.which_call = {self.cpre}_Request_{call.name}_tag;",
            f"    to_pb(request, r.module.{a}.call.{call.name}, arena);",
        ]
        if answer is None:
            out.append(f"    return pb::call<Done>(local_, r, std::move(then), [](const hotel_api_Answer&) -> std::optional<Done> {{ return Done{{}}; }});")
        else:
            out += [
                f"    return pb::call<{res}>(local_, r, std::move(then), [](const hotel_api_Answer& a) -> std::optional<{res}> {{",
                f"        if (a.which_module != hotel_api_Answer_{a}_tag || a.module.{a}.which_result != {self.cpre}_Answer_{answer.name}_tag)",
                "            return std::nullopt;",
                f"        return from_pb(a.module.{a}.result.{answer.name});",
                "    });",
            ]
        out.append("}")
        return out


def client(api_fd, modules):
    """hotel/api/client.hpp and client.cpp."""
    by_field = OrderedDict()
    for f in [x for x in api_fd.message_type if x.name == "Request"][0].field:
        if f.HasField("oneof_index"):
            by_field[f.name] = next(m for m in modules if m.api_field.name == f.name)
    hpp = [
        HEADER_NOTE.format(proto=api_fd.name),
        "// A client of the hotel's API, typed: a Local (local.hpp, its own thread, or posted to the game thread for tests) and each",
        "// module's calls, by name.",
        "//",
        "//   hotel::api::Client api(hotel, {.name = \"staff\", .grants = Grants().module<users::Api>()});",
        "//   api.users.get_user({.username = \"ann\", .online = true}, [](const Result<users::User>& user) { ... });",
        "//",
        "// Event handlers (api.commands.on_invoked...) are set before anything is sent: they are called on the client's thread.",
        "#pragma once", "",
    ]
    for m in by_field.values():
        hpp.append(f'#include "{m.fd.name[:-len(".proto")]}.api.hpp"')
    hpp += ['#include "hotel/api/local.hpp"', "", "namespace hotel::api {", "", "class Client {", "public:",
            "    Client(Api& api, Local::Options options);", "    Client(const Client&) = delete;",
            "    Client& operator=(const Client&) = delete;", "",
            "    Local& local() { return local_; }", "    bool connected() const { return local_.connected(); }", "",
            "private:", "    Local local_;  // made first, and gone last", "", "public:"]
    for name, m in by_field.items():
        hpp.append(f"    {m.name}::Api {name}{{local_}};")
    hpp += ["};", "", "}  // namespace hotel::api", ""]
    cpp = [HEADER_NOTE.format(proto=api_fd.name), '#include "hotel/api/client.hpp"', "", "namespace hotel::api {", "",
           "Client::Client(Api& api, Local::Options options) : local_(api, std::move(options)) {",
           "    local_.on_event([this](const hotel_api_Event& e) {", "        switch (e.which_module) {"]
    for name, m in by_field.items():
        cpp.append(f"            case hotel_api_Event_{name}_tag: {name}.dispatch(e.module.{name}); return;")
    cpp += ["            default: return;", "        }", "    });", "}", "", "}  // namespace hotel::api", ""]
    return "\n".join(hpp), "\n".join(cpp)


def main():
    desc, out_dir = sys.argv[1], sys.argv[2]
    fds = descriptor_pb2.FileDescriptorSet()
    fds.ParseFromString(open(desc, "rb").read())
    types = Types(fds)
    api_fd = next(fd for fd in fds.file if fd.package == "hotel.api")
    api_fields = {f.type_name: f for m in api_fd.message_type if m.name == "Request" for f in m.field}
    modules = [Module(fd, types, api_fields) for fd in fds.file if fd.name.startswith("hotel/") and fd.package != "hotel.api"]
    import os

    def write(rel, text):
        path = os.path.join(out_dir, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)

    for m in modules:
        base = m.fd.name[: -len(".proto")]
        write(base + ".api.hpp", m.header())
        write(base + ".api.cpp", m.source())
    hpp, cpp = client(api_fd, modules)
    write("hotel/api/client.hpp", hpp)
    write("hotel/api/client.cpp", cpp)


if __name__ == "__main__":
    main()
