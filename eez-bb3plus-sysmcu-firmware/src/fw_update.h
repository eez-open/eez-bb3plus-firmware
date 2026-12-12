#ifndef FW_UPDATE_H
#define FW_UPDATE_H

#include "sysmcu_protocol.h"

// Process one firmware update command and fill the reply sent in the next frame.
void fw_update_handle(const SYSMCU_FwData *cmd, SYSMCU_FwReply *reply);

// Call from the main loop; performs the reset requested by APPLY.
void fw_update_tick(void);

#endif /* FW_UPDATE_H */
