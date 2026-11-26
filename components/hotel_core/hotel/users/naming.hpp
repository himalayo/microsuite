// A user changing their own name, as Arcturus's ChangeNameCheckUsernameEvent and ConfirmChangeNameEvent, for a user allowed to
// (User::allow_name_change): the name is checked first, then that name confirmed. The rename itself is UserStore::rename, which
// the rest of the hotel follows through UserRenamed (the login, rooms, friends, saving).
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// [str name]: NameCheckResult. Too short or long (3 to 15 characters), not valid (core::USERNAME_CHARACTERS), or taken (their
// own name, another user's or an account's, or a user who may not be renamed: with four free suggestions); else available, and
// kept as the name the user may confirm.
bool on_check_name(Hotel& h, Connection& c, Reader& r);
// [str name]: the name just checked becomes the user's, who may then not change it again: NameChanged and UserData, the rest
// following UserRenamed. Their own name (in any case) keeps it, and ends the change the same way. A name not just checked does
// nothing; one taken since: NameCheckResult taken.
bool on_change_name(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
