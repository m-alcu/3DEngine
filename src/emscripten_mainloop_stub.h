#pragma once
// Turns a `while (...) { body }` desktop main loop into an Emscripten main
// loop callback (browsers cannot block in a loop):
//   EMSCRIPTEN_MAINLOOP_BEGIN { body } EMSCRIPTEN_MAINLOOP_END;

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <functional>

static std::function<void()> MainLoopForEmscriptenP;
static void MainLoopForEmscripten() { MainLoopForEmscriptenP(); }

#define EMSCRIPTEN_MAINLOOP_BEGIN MainLoopForEmscriptenP = [&]()
#define EMSCRIPTEN_MAINLOOP_END \
  ;                             \
  emscripten_set_main_loop(MainLoopForEmscripten, 0, true)
#endif
