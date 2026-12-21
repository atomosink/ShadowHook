// Copyright (c) 2021-2025 ByteDance Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//

// Created by atomosink on 2026-11-07.
// Instruction-boundary validation for intercepting at an arbitrary offset
// inside a symbol (function), for arm64, arm32 and thumb.

#include "sh_bound.h"
#include "shadowhook.h"
#include "sh_errno.h"
#include "sh_log.h"
#ifndef __aarch64__
#include <stdlib.h>
#include <string.h>
#include "arch/arm/sh_t16.h"
#include "sh_switch.h"
#include "sh_util.h"

static bool sh_bound_is_thumb32(uint16_t opcode) {
  int tmp = opcode >> 11u;
  return (tmp == 0x1d) || (tmp == 0x1e) || (tmp == 0x1f);
}

static bool sh_bound_is_it(uint16_t inst) {
  return (inst & 0xFF00u) == 0xBF00u && (inst & 0x000Fu) != 0x0000u && (inst & 0x00F0u) != 0x00F0u;
}
#endif

int sh_bound_check(uintptr_t sym_addr, size_t sym_size, size_t offset) {
  if (0 == sym_addr) return SHADOWHOOK_ERRNO_NOT_FOUND;
  if (offset >= sym_size) {
    SH_LOG_WARN("sh_bound_check: offset %zu out of symbol size %zu", offset, sym_size);
    return SHADOWHOOK_ERRNO_BAD_OFFSET;
  }

#if defined(__aarch64__)
  // arm64: instructions are fixed 4-byte and 4-byte aligned. The rewrite engine
  // (sh_a64_rewrite) handles all PC-relative instructions, so any aligned
  // instruction is safe to relocate.
  if (0 != offset % 4) {
    SH_LOG_WARN("sh_bound_check: arm64 offset %zu not 4-byte aligned", offset);
    return SHADOWHOOK_ERRNO_BAD_OFFSET;
  }
  if (sym_size - offset < 4) {
    SH_LOG_WARN("sh_bound_check: arm64 offset %zu has a truncated instruction", offset);
    return SHADOWHOOK_ERRNO_BAD_OFFSET;
  }
  return 0;
#else
  if (!SH_UTIL_IS_THUMB(sym_addr)) {
    // A32: instructions are fixed 4-byte and 4-byte aligned.
    if (0 != offset % 4) {
      SH_LOG_WARN("sh_bound_check: a32 offset %zu not 4-byte aligned", offset);
      return SHADOWHOOK_ERRNO_BAD_OFFSET;
    }
    if (sym_size - offset < 4) {
      SH_LOG_WARN("sh_bound_check: a32 offset %zu has a truncated instruction", offset);
      return SHADOWHOOK_ERRNO_BAD_OFFSET;
    }
    return 0;
  }

  // thumb (T16/T32 mixed): walk instructions linearly from the symbol start.
  // Read original instructions from existing hook backups so earlier hooks or
  // intercepts in the same symbol do not skew the scan.
  sym_addr = SH_UTIL_CLEAR_BIT0(sym_addr);
  uint8_t *code = NULL;
  if (offset > 0) {
    code = (uint8_t *)malloc(offset);
    if (NULL == code) return SHADOWHOOK_ERRNO_OOM;
    sh_switch_read_orig_code(sym_addr, code, offset);
  }

  int r = 0;
  size_t pos = 0;
  size_t it_block_remaining = 0;  // remaining conditional instructions of current IT block
  bool it_block_first = false;
  while (pos < offset) {
    if (offset - pos < 2) {
      SH_LOG_WARN("sh_bound_check: thumb offset %zu not on instruction boundary", offset);
      r = SHADOWHOOK_ERRNO_BAD_OFFSET;
      goto end;
    }
    uint16_t inst;
    memcpy(&inst, code + pos, 2);
    size_t inst_len;
    bool cur_is_it = false;

    if (sh_bound_is_thumb32(inst)) {
      inst_len = 4;
    } else {
      inst_len = 2;
      if (sh_bound_is_it(inst)) {
        // IT instruction (T1): block size = 4 - trailing zeros of the nonzero
        // mask (ARM ARM), i.e. 1-4 instructions.
        uint16_t mask = inst & 0x000Fu;
        it_block_remaining = (mask & 0x1u) ? 4 : (mask & 0x2u) ? 3 : (mask & 0x4u) ? 2 : 1;
        it_block_first = true;
        cur_is_it = true;
      }
    }

    if (pos + inst_len > offset) {
      // offset falls into the middle of a 32-bit instruction
      SH_LOG_WARN("sh_bound_check: thumb offset %zu splits a 32-bit instruction", offset);
      r = SHADOWHOOK_ERRNO_BAD_OFFSET;
      goto end;
    }

    pos += inst_len;
    if (cur_is_it) {
      // The IT instruction itself is only allowed when it is the target. Once
      // the scan has passed it, every following member is inside the block.
      it_block_first = false;
    } else if (it_block_remaining > 0) {
      it_block_remaining--;
    }
  }

  // the instruction just before the target started an IT block and the target
  // is one of its conditional members (it_block_first is only true when the
  // IT instruction itself is at the target, which is allowed)
  if (it_block_remaining > 0 && !it_block_first) {
    SH_LOG_WARN("sh_bound_check: thumb offset %zu is inside an IT block", offset);
    r = SHADOWHOOK_ERRNO_BAD_OFFSET;
    goto end;
  }

  // The target instruction must be fully inside the symbol range.
  if (sym_size - offset < 2) {
    SH_LOG_WARN("sh_bound_check: thumb offset %zu has a truncated instruction", offset);
    r = SHADOWHOOK_ERRNO_BAD_OFFSET;
    goto end;
  }
  uint16_t inst;
  sh_switch_read_orig_code(sym_addr + offset, &inst, 2);
  if (sh_bound_is_thumb32(inst)) {
    if (sym_size - offset < 4) {
      SH_LOG_WARN("sh_bound_check: thumb offset %zu has a truncated 32-bit instruction", offset);
      r = SHADOWHOOK_ERRNO_BAD_OFFSET;
      goto end;
    }
    uint16_t pair[2];
    sh_switch_read_orig_code(sym_addr + offset, pair, 4);
    uint16_t high = pair[0];
    uint16_t low = pair[1];
    // BL/BLX (T1/T2): 11110 S imm10H 11 J1 x J2 imm10L
    if ((high & 0xF800u) == 0xF000u && (low & 0xC000u) == 0xC000u) {
      SH_LOG_WARN("sh_bound_check: thumb offset %zu is BL/BLX", offset);
      r = SHADOWHOOK_ERRNO_BAD_OFFSET;
      goto end;
    }
  } else {
    // T16 SVC: 11011111; T16 BLX (register): 010001 111 Rm 000
    if ((inst & 0xFF00u) == 0xDF00u) {
      SH_LOG_WARN("sh_bound_check: thumb offset %zu is SVC", offset);
      r = SHADOWHOOK_ERRNO_BAD_OFFSET;
      goto end;
    }
    if ((inst & 0xFF87u) == 0x4780u) {
      SH_LOG_WARN("sh_bound_check: thumb offset %zu is BLX", offset);
      r = SHADOWHOOK_ERRNO_BAD_OFFSET;
      goto end;
    }
    // T16 conditional branch B<c>: 1101 cccc (branches themselves are safe to
    // relocate by the rewrite engine)
  }

end:
  if (NULL != code) free(code);
  return r;
#endif
}
