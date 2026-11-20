// RCON over the USB serial port (UART0, 115200 baud, the same port as the log), modelled on Arcturus's RCON.
//
// One JSON request per line:   {"key":"giveeffect","data":{"username":"admin","effect_id":7,"duration":3600}}
// One reply line per request:  RCON {"status":0,"message":""}
// The "RCON " prefix tells replies apart from log lines. status: 0 ok, 1 error, 2 user not found, 4 system error.
//
// Commands run on the HTTP server's task, like everything else that touches users. There is no authentication: anyone with the USB
// cable controls every user.
#pragma once

namespace rcon {

void start();  // starts the task that reads the serial port

}  // namespace rcon
