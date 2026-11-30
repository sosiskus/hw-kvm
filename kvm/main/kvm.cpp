#include "fsmStates.h"
#include "supervisor.h"
#include <stdio.h>

FSM_INITIAL_STATE(SupervisorStates, stInitial)

extern "C" void app_main(void)
{
  // Supervisor::get();

  // start fsm, ensuring that supervisor constructor is being called
  SupervisorStates::start();
}
