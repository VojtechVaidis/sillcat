#pragma once
bool bootRegister();        // call once at start; true means recovery mode
void bootHealthy();         // forget recorded crashes
void restartAfterUpdate();  // forget crashes and restart into the new firmware
