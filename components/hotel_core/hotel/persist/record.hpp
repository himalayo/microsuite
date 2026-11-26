// Reading and writing the fields of a saved record (hotel/persist), for the modules that save their part of one: each listens to
// UserSaving and UserLoading (RoomSaving, RoomLoading), writes its fields into the record and reads them back (hotel/events.hpp).
//
// Reading never fails: a field missing, of the wrong type or out of range is the fallback given (often what the user has already),
// so a record saved before a field existed, or edited by hand, still loads.
#pragma once

#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>

#include "cJSON.h"
#include "core/clock.hpp"

namespace hotel::record {

// What to add to a time on core::now_us()'s clock, in seconds, to make it Unix time (and to take off a saved time to bring it
// back): times are saved as Unix seconds, since the clock starts again with the process.
inline int64_t unix_offset_s() { return int64_t(std::time(nullptr)) - core::now_us() / core::US_PER_S; }

inline const cJSON* item(const cJSON* o, const char* name) { return cJSON_GetObjectItemCaseSensitive(o, name); }

// A number out of range (a hand-edited 1e30, say) is the nearest that fits: casting it would be undefined.
inline int64_t clamped(double d, int64_t lo, int64_t hi) {
    if (!(d > double(lo))) return lo;  // NaN too
    if (!(d < double(hi))) return hi;  // double(INT64_MAX) is 2^63, itself out of range
    return int64_t(d);
}

inline int64_t number(const cJSON* o, const char* name, int64_t fallback, int64_t lo = INT64_MIN, int64_t hi = INT64_MAX) {
    const cJSON* v = item(o, name);
    return cJSON_IsNumber(v) ? clamped(v->valuedouble, lo, hi) : fallback;
}

inline int32_t int32(const cJSON* o, const char* name, int32_t fallback) {
    return int32_t(number(o, name, fallback, INT32_MIN, INT32_MAX));
}

inline uint32_t uint32(const cJSON* o, const char* name, uint32_t fallback) {
    return uint32_t(number(o, name, fallback, 0, UINT32_MAX));
}

inline std::string string(const cJSON* o, const char* name, std::string_view fallback = "") {
    const cJSON* v = item(o, name);
    return cJSON_IsString(v) ? std::string(v->valuestring) : std::string(fallback);
}

inline double real(const cJSON* o, const char* name, double fallback) {
    const cJSON* v = item(o, name);
    return cJSON_IsNumber(v) && std::isfinite(v->valuedouble) ? v->valuedouble : fallback;
}

inline bool boolean(const cJSON* o, const char* name, bool fallback) {
    const cJSON* v = item(o, name);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : fallback;
}

// A saved Unix time, as a time on core::now_us()'s clock; fallback when there is none.
inline int64_t time_s(const cJSON* o, const char* name, int64_t fallback) {
    return cJSON_IsNumber(item(o, name)) ? number(o, name, 0) - unix_offset_s() : fallback;
}

inline void add(cJSON* o, const char* name, int64_t v) { cJSON_AddNumberToObject(o, name, double(v)); }
inline void add(cJSON* o, const char* name, const std::string& v) { cJSON_AddStringToObject(o, name, v.c_str()); }
inline void add_bool(cJSON* o, const char* name, bool v) { cJSON_AddBoolToObject(o, name, v); }
// A time on core::now_us()'s clock, as Unix seconds.
inline void add_time(cJSON* o, const char* name, int64_t s) { add(o, name, s + unix_offset_s()); }

// [[a, b], ...], of two int32 members of each element.
void add_pairs(cJSON* o, const char* name, auto&& range, auto first, auto second) {
    cJSON* a = cJSON_CreateArray();
    for (const auto& x : range) {
        cJSON* p = cJSON_CreateArray();
        cJSON_AddItemToArray(p, cJSON_CreateNumber(double(x.*first)));
        cJSON_AddItemToArray(p, cJSON_CreateNumber(double(x.*second)));
        cJSON_AddItemToArray(a, p);
    }
    cJSON_AddItemToObject(o, name, a);
}

// fn(a, b) for each [a, b] of two numbers.
template <class Fn>
void each_pair(const cJSON* o, const char* name, Fn fn) {
    const cJSON* a = item(o, name);
    if (!cJSON_IsArray(a)) return;
    const cJSON* p = nullptr;
    cJSON_ArrayForEach(p, a) {
        const cJSON* x = cJSON_GetArrayItem(p, 0);
        const cJSON* y = cJSON_GetArrayItem(p, 1);
        if (cJSON_IsNumber(x) && cJSON_IsNumber(y))
            fn(int32_t(clamped(x->valuedouble, INT32_MIN, INT32_MAX)), int32_t(clamped(y->valuedouble, INT32_MIN, INT32_MAX)));
    }
}

// [n, ...], of int32 ids.
void add_ids(cJSON* o, const char* name, auto&& ids) {
    cJSON* a = cJSON_CreateArray();
    for (const int32_t id : ids) cJSON_AddItemToArray(a, cJSON_CreateNumber(id));
    cJSON_AddItemToObject(o, name, a);
}

// fn(id) for each number of the array from lo to hi: ids (from 1) unless told otherwise.
template <class Fn>
void each_id(const cJSON* o, const char* name, Fn fn, double lo = 1, double hi = INT32_MAX) {
    const cJSON* a = item(o, name);
    if (!cJSON_IsArray(a)) return;
    const cJSON* id = nullptr;
    cJSON_ArrayForEach(id, a) if (cJSON_IsNumber(id) && id->valuedouble >= lo && id->valuedouble <= hi) fn(int32_t(id->valuedouble));
}

// An array of objects: fill(element) for each, which fills a new object.
template <class Fill>
void add_objects(cJSON* o, const char* name, auto&& range, Fill fill) {
    cJSON* a = cJSON_CreateArray();
    for (const auto& x : range) {
        cJSON* e = cJSON_CreateObject();
        fill(e, x);
        cJSON_AddItemToArray(a, e);
    }
    cJSON_AddItemToObject(o, name, a);
}

// fn(element) for each object of the array (and anything else in it: fn reads fields of what is not an object as missing).
template <class Fn>
void each_object(const cJSON* o, const char* name, Fn fn) {
    const cJSON* a = item(o, name);
    if (!cJSON_IsArray(a)) return;
    const cJSON* e = nullptr;
    cJSON_ArrayForEach(e, a) fn(e);
}

}  // namespace hotel::record
