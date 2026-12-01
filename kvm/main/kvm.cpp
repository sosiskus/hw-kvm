#include "fsmStates.h"
#include "supervisor.h"
#include <stdio.h>

FSM_INITIAL_STATE(SupervisorStates, stInitial)

extern "C" void app_main(void)
{
  // own task cos app_main stack is too small for the FSM and WiFi
  xTaskCreate(
      [](void *)
      {
        SupervisorStates::start();
        Supervisor::get().runEventLoop();
      },
      "supervisor", 8192, nullptr, 5, nullptr);
}
