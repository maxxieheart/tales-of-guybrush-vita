// Script-API call log in the oracle's format (tests/oracle/d3d9_proxy, tools/oracle_diff.py).
// Off unless the environment variable TOMI_API_LOG names a file. When on, every API function is
// registered through a logging closure that writes, per call:
//   >  seq  frame  ms  thread  depth  name  file:line  args
//   <  seq  frame  ms  thread  depth  name  nres|yield  results
// with values written exactly as the PC proxy writes them (numbers "%.9g" of the float, strings
// escaped and cut at 300 bytes, other types by name), so the two logs compare line by line.
#pragma once

struct lua_State;
typedef int (*lua_CFunction)(lua_State *);

namespace tt {
namespace api_log {

bool enabled();                       // TOMI_API_LOG set and the file open
void reg(const char *name, bool ported);                 // a "#reg" line
void push(lua_State *L, const char *name, lua_CFunction fn);  // pushes the logging closure
void note(const char *fmt, ...);      // a "# ..." line
void frame();                         // one engine update done
void close();

// The PC oracle's clock and random numbers (docs/verification.md): time() fixed at
// 2010-01-01 12:00 UTC (as the proxy's _time64) and MSVC's rand() (state * 214013 + 2531011,
// (state >> 16) & 0x7fff, RAND_MAX 32767) for math.random / randomseed and RandomFloat.
void use_oracle_time_and_rand();

}  // namespace api_log
}  // namespace tt
