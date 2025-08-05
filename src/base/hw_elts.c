/**************************************************************************
 * C S 429 system emulator
 * 
 * hw_elts.c - Module for emulating hardware elements.
 * 
 * Copyright (c) 2022, 2023, 2024, 2025. 
 * Authors: S. Chatterjee, Z. Leeper., P. Jamadagni 
 * All rights reserved.
 * May not be used, modified, or copied without permission.
 **************************************************************************/ 

#include <assert.h>
#include "hw_elts.h"
#include "mem.h"
#include "machine.h"
#include "err_handler.h"

extern machine_t guest;

comb_logic_t 
imem(uint64_t imem_addr,
     uint32_t *imem_rval, bool *imem_err) {
    // imem_addr must be in "instruction memory" and a multiple of 4
    *imem_err = (!addr_in_imem(imem_addr) || (imem_addr & 0x3U));
    *imem_rval = (uint32_t) mem_read_I(imem_addr);
}

comb_logic_t
regfile(uint8_t src1, uint8_t src2, uint8_t dst, uint64_t val_w,
        bool w_enable,
        uint64_t *val_a, uint64_t *val_b) {
    if (src1 == 31) {
        *val_a = guest.proc->SP;
    } else if (src1 >= 32) {
        *val_a = 0;
    } else {
        *val_a = guest.proc->GPR[src1];
    }

    
    if (src2 == 31) {
        *val_b = guest.proc->SP;  
    } else if (src2 >= 32) {
        *val_b = 0;
    } else {
        *val_b = guest.proc->GPR[src2];
    }

    if(w_enable) {
        if(dst == 31) {
            guest.proc->SP = val_w;
        } else if (dst >= 32) {
        } else{
            guest.proc->GPR[dst] = val_w;
        }
    }
}

static bool 
cond_holds(cond_t cond, uint8_t flags) {
    bool N = GET_NF(flags);
    bool Z = GET_ZF(flags);
    bool C = GET_CF(flags);
    bool V = GET_VF(flags);
    switch (cond) {
        case C_EQ: return Z;
        case C_NE: return !Z;
        case C_CS: return C;
        case C_CC: return !C;
        case C_MI: return N;
        case C_PL: return !N;
        case C_VS: return V;
        case C_VC: return !V;
        case C_HI: return C && !V;
        case C_LS: return !(C && !Z);
        case C_GE: return N == V;
        case C_LT: return N != V;
        case C_GT: return !Z && (N == V);
        case C_LE: return Z || (N != V);
        case C_AL: return true;
        case C_NV: return true;
        case C_ERROR: return false;
        default: return true;
    }
}

comb_logic_t 
alu(uint64_t alu_vala, uint64_t alu_valb, uint8_t alu_valhw, alu_op_t ALUop, bool set_flags, cond_t cond, 
    uint64_t *val_e, bool *cond_val, uint8_t *nzcv) {
    // Store original flags for condition evaluation
    uint8_t old_nzcv = *nzcv; 
    
    switch (ALUop) {
        case PLUS_OP : {
            *val_e = alu_vala + alu_valb;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = (*val_e < alu_vala);
                bool overflow = (((alu_vala >> 63) == (alu_valb >> 63)) && 
                               ((alu_vala >> 63) != ((*val_e) >> 63)));
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        case MINUS_OP : {
            // Special case: subtraction from zero always carries
            if (alu_valb == 0) {
                *val_e = alu_vala;
                if (set_flags) {
                    bool negative = ((*val_e) >> 63) & 0x1;
                    bool zero = (*val_e == 0);
                    // Always carry when subtracting zero
                    bool carry = 1;
                    bool overflow = 0; // No overflow when subtracting zero
                    *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
                }
            } else {
                // Calculate negated second operand for subtraction
                uint64_t neg_valb = ~alu_valb + 1;
                *val_e = alu_vala + neg_valb;
                
                if (set_flags) {
                    bool negative = ((*val_e) >> 63) & 0x1;
                    bool zero = (*val_e == 0);
                    bool carry = (alu_vala >= alu_valb); // Borrow in subtraction
                    
                    // For subtraction as addition with negated operand:
                    // Overflow occurs when the signs of alu_vala and -alu_valb are the same
                    // and the result sign differs from alu_vala's sign
                    bool neg_valb_sign = ((neg_valb >> 63) & 0x1);
                    bool vala_sign = ((alu_vala >> 63) & 0x1);
                    bool result_sign = (((*val_e) >> 63) & 0x1);
                    
                    bool overflow = ((vala_sign == neg_valb_sign) && (vala_sign != result_sign));
                    
                    *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
                }
            }
            break;
        }
        case INV_OP : {
            *val_e = alu_vala | (~alu_valb);
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = 0;
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        case OR_OP : {
            *val_e = alu_vala | alu_valb;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = 0;
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        case EOR_OP : {
            *val_e = alu_vala ^ alu_valb;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = 0;
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        case AND_OP : {
            *val_e = alu_vala & alu_valb;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = 0;
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        case MOV_OP : {
            *val_e = alu_vala | (alu_valb << alu_valhw);
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = 0;
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        
        case LSL_OP : {
            uint8_t shift = alu_valb & 0x3F;
            *val_e = alu_vala << shift;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry;
                if (shift > 0) {
                    if (shift <= 64) {
                        carry = (shift == 64) ? (alu_vala & 0x1) : 
                                               ((alu_vala >> (64 - shift)) & 0x1);
                    } else {
                        carry = 0;
                    }
                } else {
                    carry = (old_nzcv >> 1) & 0x1;
                }
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }

        case LSR_OP : {
            uint8_t shift = alu_valb & 0x3F;
            *val_e = alu_vala >> shift;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry;
                if (shift > 0) {
                    if (shift <= 64) {
                        carry = (shift == 64) ? ((alu_vala >> 63) & 0x1) : 
                                               ((alu_vala >> (shift - 1)) & 0x1);
                    } else {
                        carry = 0;
                    }
                } else {
                    carry = (old_nzcv >> 1) & 0x1;
                }
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }

        case ASR_OP : {
            uint8_t shift = alu_valb & 0x3F;
            *val_e = (int64_t)alu_vala >> shift;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry;
                if (shift > 0) {
                    if (shift <= 64) {
                        carry = (shift == 64) ? ((alu_vala >> 63) & 0x1) : 
                                               ((alu_vala >> (shift - 1)) & 0x1);
                    } else {
                        carry = (alu_vala >> 63) & 0x1;
                    }
                } else {
                    carry = (old_nzcv >> 1) & 0x1;
                }
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }

        case PASS_A_OP : {
            *val_e = alu_vala;
            if (set_flags) {
                bool negative = ((*val_e) >> 63) & 0x1;
                bool zero = (*val_e == 0);
                bool carry = 0;
                bool overflow = 0;
                *nzcv = (negative << 3) | (zero << 2) | (carry << 1) | overflow;
            }
            break;
        }
        
        default:
            *val_e = 0xFEEDFACEDEADBEEF;
            break;
    }
    
    *cond_val = cond_holds(cond, set_flags ? *nzcv : old_nzcv);
    
    return;
}

comb_logic_t 
dmem(uint64_t dmem_addr, uint64_t dmem_wval, bool dmem_read, bool dmem_write, 
     uint64_t *dmem_rval, bool *dmem_err) {
    if(!dmem_read && !dmem_write) {
        return;
    }
    // dmem_addr must be in "data memory" and a multiple of 8
    *dmem_err = (!addr_in_dmem(dmem_addr) || (dmem_addr & 0x7U));
    if (is_special_addr(dmem_addr)) *dmem_err = false;
    if (dmem_read) *dmem_rval = (uint64_t) mem_read_L(dmem_addr);
    if (dmem_write) mem_write_L(dmem_addr, dmem_wval);
}