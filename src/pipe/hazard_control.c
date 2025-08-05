/**************************************************************************
 * C S 429 system emulator
 *
 * Bubble and stall checking logic.
 * STUDENT TO-DO:
 * Implement logic for hazard handling.
 *
 * handle_hazards is called from proc.c with the appropriate
 * parameters already set, you must implement the logic for it.
 *
 * You may optionally use the other three helper functions to
 * make it easier to follow your logic.
 **************************************************************************/

#include "hazard_control.h"
#include "machine.h"
 
extern machine_t guest;
extern mem_status_t dmem_status;
 
void pipe_control_stage(proc_stage_t stage, bool bubble, bool stall) {
  pipe_reg_t *pipe;
  switch (stage) {
  case S_FETCH:
    pipe = F_instr;
    break;
  case S_DECODE:
    pipe = D_instr;
    break;
  case S_EXECUTE:
    pipe = X_instr;
    break;
  case S_MEMORY:
    pipe = M_instr;
    break;
  case S_WBACK:
    pipe = W_instr;
    break;
  default:
    printf("Error: incorrect stage provided to pipe control.\n");
    return;
  }
  if (bubble && stall) {
    printf("Error: cannot bubble and stall at the same time.\n");
    pipe->ctl = P_ERROR;
  }
  if (pipe->ctl == P_ERROR)
    return;

  if (bubble) {
    pipe->ctl = P_BUBBLE;
  } else if (stall) {
    pipe->ctl = P_STALL;
  } else {
    pipe->ctl = P_LOAD;
  }
}
 
bool check_ret_hazard(opcode_t D_opcode) {
  return (D_opcode == OP_RET);
}


 
bool check_mispred_branch_hazard(opcode_t X_opcode, bool X_condval) {
  return (X_opcode == OP_B_COND && !X_condval);
}
 
bool check_load_use_hazard(opcode_t D_opcode, uint8_t D_src1, uint8_t D_src2,
                           opcode_t X_opcode, uint8_t X_dst) {
  if (D_opcode == OP_NOP || D_opcode == OP_RET)
    return false;
    
  if (X_opcode != OP_LDUR) 
    return false;
    
  return (D_src1 == X_dst || D_src2 == X_dst);
}
 
bool error(stat_t status) {
  return (status != STAT_AOK && status != STAT_BUB);
}

void set_pipeline_controls(bool f_bubble, bool f_stall, 
                          bool d_bubble, bool d_stall,
                          bool x_bubble, bool x_stall,
                          bool m_bubble, bool m_stall,
                          bool w_bubble, bool w_stall) {
  pipe_control_stage(S_FETCH, f_bubble, f_stall);
  pipe_control_stage(S_DECODE, d_bubble, d_stall);
  pipe_control_stage(S_EXECUTE, x_bubble, x_stall);
  pipe_control_stage(S_MEMORY, m_bubble, m_stall);
  pipe_control_stage(S_WBACK, w_bubble, w_stall);
}
 
comb_logic_t handle_hazards(opcode_t D_opcode, uint8_t D_src1, uint8_t D_src2,
                           uint64_t D_val_a, opcode_t X_opcode, uint8_t X_dst,
                           bool X_condval) {
    
  if (dmem_status == IN_FLIGHT) {
    set_pipeline_controls(
      false, true,
      false, true,
      false, true,
      false, true,
      false, false
    );
    return;
  }
  
  if (error(X_out->status)) {
    set_pipeline_controls(
      false, true,
      false, true,
      false, false,
      false, false,
      false, false
    );
    return;
  }
  else if (error(W_in->status)) {
    set_pipeline_controls(
      false, true,
      false, true,
      false, true,
      false, true,
      false, false
    );
    return;
  }
  else if (error(W_out->status)) {
    set_pipeline_controls(
      false, true,
      false, true,
      false, true,
      false, true,
      false, true
    );
    return;
  }
  else if (X_opcode == OP_LDUR && D_opcode == OP_RET && X_dst == 30) {
    set_pipeline_controls(
      false, true,
      false, true,
      true, false,
      false, false,
      false, false
    );
    return;
  }
  else if (check_load_use_hazard(D_opcode, D_src1, D_src2, X_opcode, X_dst)) {
    set_pipeline_controls(
      false, true,
      false, true,
      true, false,
      false, false,
      false, false
    );
    return;
  }
  else if (check_mispred_branch_hazard(X_opcode, X_condval)) {
    set_pipeline_controls(
      false, false,
      true, false,
      true, false,
      false, false,
      false, false
    );
    
    if (check_ret_hazard(D_opcode)) {
      set_pipeline_controls(
        false, false,
        true, false,
        true, false,
        false, false,
        false, false
      );
    }
    return;
  }
  else if (check_ret_hazard(D_opcode)) {
    set_pipeline_controls(
      false, true,
      true, false,
      false, false,
      false, false,
      false, false
    );
    return;
  }
  else {
    set_pipeline_controls(
      false, false,
      false, false,
      false, false,
      false, false,
      false, false
    );
  }
}