/**************************************************************************
 * C S 429 system emulator
 *
 * instr_Decode.c - Decode stage of instruction processing pipeline.
 **************************************************************************/

#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include "instr.h"
#include "instr_pipeline.h"
#include "forward.h"
#include "machine.h"
#include "hw_elts.h"

#include "pthread.h"

#define SP_NUM 31
#define XZR_NUM 32

extern machine_t guest;
extern mem_status_t dmem_status;

extern pthread_barrier_t cycle_end;
extern pthread_barrier_t latch_end;

extern int64_t W_wval;

static comb_logic_t extract_immval(uint32_t insnbits, opcode_t op, int64_t *imm,
                                   bool *is_immediate);


static comb_logic_t generate_DXMW_control(opcode_t op, d_ctl_sigs_t *D_sigs,
                                            x_ctl_sigs_t *X_sigs,
                                            m_ctl_sigs_t *M_sigs,
                                            w_ctl_sigs_t *W_sigs) {
    W_sigs->w_enable = true;
    W_sigs->wval_sel = false;


    if(op == OP_NOP || op == OP_HLT || op == OP_ERROR) {
        M_sigs->dmem_write = false;
        W_sigs->w_enable = false;

    }

    switch(op) {
        case (OP_STUR) : {
             M_sigs->dmem_read = false;
             M_sigs->dmem_write = true;
             D_sigs->src2_sel = true;
             W_sigs->w_enable = false;
             break;
        }
        case (OP_LDUR) : {
            M_sigs->dmem_read = true;
            W_sigs->wval_sel = true;
            M_sigs->dmem_write = false; 
            break;
        }
        default: {
            M_sigs->dmem_read = false;
            M_sigs->dmem_write = false;
        }
    }

    if (op == OP_B || op == OP_B_COND || op == OP_RET) {
        W_sigs->w_enable = false;
    }if (op == OP_BL) {
        W_sigs->dst_sel = true;
    }

    if (op ==  OP_ADDS_RR || op ==  OP_SUBS_RR ||op ==  OP_CMP_RR || op ==  OP_CMN_RR || op ==  OP_TST_RR || op ==  OP_ADDS_RR
    || op ==  OP_ANDS_RR) {
        X_sigs->set_flags = true;
    } else {
        X_sigs->set_flags = false;
    }

    bool is_immediate;
    extract_immval(0, op, NULL, &is_immediate);
    X_sigs->valb_sel = !is_immediate; 
}

/*
	* Logic for extracting the immediate value for M-, I-, and RI-format instructions.
	* STUDENT TO-DO:
	* Extract the immediate value and write it to *imm.
	*/
static comb_logic_t extract_immval(uint32_t insnbits, opcode_t op,
										int64_t *imm, bool *is_imm) {

    int64_t discard;
    if (!imm) {
        imm = &discard;
        *is_imm = true;
    }

    switch (op) {
        case OP_LDUR:
        case OP_STUR:
            *imm = bitfield_s64(insnbits, 12, 9);
            break;

        case OP_MOVZ:
        case OP_MOVK:
            *imm = bitfield_u32(insnbits, 5, 16);
            break;
            
        case OP_ADD_RI:
        case OP_SUB_RI:
            *imm = bitfield_u32(insnbits, 10, 12);
            break;

        case OP_LSL:
            {
                uint8_t special = bitfield_u32(insnbits, 31, 1);
                uint8_t immhelp = bitfield_u32(insnbits, 16, 6);
                uint32_t size = 1 << (5 + special);
                *imm = size - immhelp;
                break;
            }

        case OP_LSR:
            {
                uint8_t immr = bitfield_u32(insnbits, 16, 6);
                *imm = immr;
                break;
            }
        case OP_ASR:
            {
                uint8_t immr = bitfield_u32(insnbits, 10, 12);
                *imm = immr;
                break;
            }
        case OP_UBFM:
            
        case OP_ADRP:
                *imm = ((bitfield_s64(insnbits, 5, 19) << 2) | bitfield_u32(insnbits, 29, 2)) << 12;
                break;
            
        default:
            if (is_imm) {
                *is_imm = false;
            }

            if (imm) {
                *imm = 0; 
            }
    }
    return;
}

/*
	* Logic for determining the ALU operation needed for this opcode.
	* STUDENT TO-DO:
	* Determine the ALU operation based on the given opcode
	* and write it to *ALU_op.
	*/
static comb_logic_t
decide_alu_op(opcode_t op, alu_op_t *ALU_op) {
    switch (op) {
        case OP_LDUR:
        case OP_STUR:
        case OP_ADD_RI:
        case OP_ADDS_RR:
        case OP_CMN_RR:    
        case OP_ADRP:
            *ALU_op = PLUS_OP;
            break;
    
        case OP_SUB_RI:
        case OP_SUBS_RR:
        case OP_CMP_RR:    
            *ALU_op = MINUS_OP;
            break;
            
        case OP_ANDS_RR:
        case OP_TST_RR:    
            *ALU_op = AND_OP;
            break;
            
        case OP_ORR_RR:
            *ALU_op = OR_OP;
            break;
            
        case OP_EOR_RR:
            *ALU_op = EOR_OP;
            break;

        case OP_MVN:
            *ALU_op = INV_OP;
            break;
            
        case OP_LSL:
            *ALU_op = LSL_OP;
            break;
            
        case OP_LSR:  
            *ALU_op = LSR_OP;
            break;

        case OP_UBFM:  
            break;
            
        case OP_ASR:
            *ALU_op = ASR_OP;
            break;
            
        case OP_MOVK:
        case OP_MOVZ:
            *ALU_op = MOV_OP;
            break;
            
        case OP_NOP:
        case OP_B:
        case OP_BL:
        case OP_B_COND:
        case OP_RET:
        case OP_HLT:
        default:
            *ALU_op = PASS_A_OP;
            break;
    }  
    return;
}

/*
	* Utility functions for copying over control signals across a stage.
	* STUDENT TO-DO:
	* Copy the input signals from the input side of the pipeline
	* register to the output side of the register.
	*/

comb_logic_t copy_m_ctl_sigs(m_ctl_sigs_t *dest, m_ctl_sigs_t *src) {
    *dest = *src;
}

comb_logic_t copy_w_ctl_sigs(w_ctl_sigs_t *dest, w_ctl_sigs_t *src) {
    *dest = *src;
}


comb_logic_t extract_regs(uint32_t insnbits, opcode_t op, uint8_t *src1,
                          uint8_t *src2, uint8_t *dst) {
    *dst = bitfield_u32(insnbits, 0, 5);
    *src1 = bitfield_u32(insnbits, 5, 5);
    *src2 = bitfield_u32(insnbits, 16, 5);

    switch(op) {
        case OP_MOVK:
            *src1 = *dst;  
            break;
            
        case OP_MOVZ:
            *src1 = XZR_NUM;  
            break;
            
        case OP_STUR:
            *src2 = *dst;  
            break;
            
        case OP_BL:
            *dst = 30;  
            break;
            
        default:
            break;
    }

    if (op == OP_ADDS_RR || op == OP_CMN_RR || op == OP_SUBS_RR || 
        op == OP_CMP_RR || op == OP_MVN || op == OP_ORR_RR || 
        op == OP_EOR_RR || op == OP_ANDS_RR || op == OP_TST_RR || 
        op == OP_LSL || op == OP_LSR || op == OP_ASR || op == OP_RET) {
        
        if (*dst == 31) *dst = XZR_NUM;
        if (*src1 == 31) *src1 = XZR_NUM;
        if (*src2 == 31) *src2 = XZR_NUM;
    }
    else if (op == OP_LDUR) {
        if (*dst == 31) *dst = XZR_NUM;
    }
    
    return;
}
/*
	* Decode stage logic.
	* STUDENT TO-DO:
	* Implement the decode stage.
	*
	* Use `in` as the input pipeline register,
	* and update the `out` pipeline register as output.
	* Additionally, make sure the register file is updated
	* with W_out's output when you call it in this stage.
	*
	* You will also need the following helper functions:
	* generate_DXMW_control, regfile, extract_immval,
	* and decide_alu_op.
	*/

comb_logic_t decode_instr(d_instr_impl_t *in, x_instr_impl_t *out) {
    out->op = in->op;
    out->print_op = in->print_op;
    out->seq_succ_PC = in->multipurpose_val.seq_succ_PC;    
    out->status = in->status;
    

    d_ctl_sigs_t d_sigs;
    x_ctl_sigs_t *x_sigs = &out->X_sigs;
    m_ctl_sigs_t *m_sigs = &out->M_sigs;
    w_ctl_sigs_t *w_sigs = &out->W_sigs;
    generate_DXMW_control(in->op, &d_sigs, x_sigs, m_sigs, w_sigs);

    decide_alu_op(in->op, &out->ALU_op);

    w_ctl_sigs_t active_wback_sigs = W_out->W_sigs;
    bool w_enable = active_wback_sigs.w_enable;
    uint8_t wback_dst = W_out->dst;
    int64_t wval = W_wval;
    
    uint8_t src1 = 0, src2 = 0, dst = 0;
    extract_regs(in->insnbits, in->op, &src1, &src2, &dst);
    out->dst = dst;
    
    if (in->op == OP_MOVK || in->op == OP_MOVZ) {
        out->val_hw = bitfield_u32(in->insnbits, 21, 2) << 4;
    } else {
        out->val_hw = 0;
    }

    if (in->op == OP_B_COND) {
        out->cond = (cond_t)bitfield_u32(in->insnbits, 0, 4);
    } 

    regfile(src1, src2, wback_dst, wval, w_enable, &out->val_a, &out->val_b);
    
    extract_immval(in->insnbits, in->op, &out->val_imm, NULL);

    forward_reg(src1, src2, X_out->dst, M_out->dst, W_out->dst, M_in->val_ex,
                M_out->val_ex, W_in->val_mem, W_out->val_ex, W_out->val_mem,
                M_out->W_sigs.wval_sel, W_out->W_sigs.wval_sel,
                X_out->W_sigs.w_enable, M_out->W_sigs.w_enable, W_out->W_sigs.w_enable,
                &out->val_a, &out->val_b);

    if(in->op == OP_ADRP) {
        out->val_a = in->multipurpose_val.adrp_val;
    }

    if (in->op == OP_MOVK || in->op == OP_MOVZ) {
        out->val_a &= ~(0xffffUL << out->val_hw);
    }
}
