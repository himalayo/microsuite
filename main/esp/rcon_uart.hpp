// RCON on the USB serial port (UART0, 115200 baud, the same port as the log): reads request lines and prints each reply as
// "RCON {...}". The commands themselves are hotel_core's rcon::run, run on the game thread.
#pragma once

namespace esp {

void start_rcon_uart();

}  // namespace esp
