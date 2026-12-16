/*
 * Supercard SD bus routines for the NDS ARM9 (GBA slot), reads and writes.
 * Adapted for Longge DS from SuperFW's src/supercard_io.S (SuperChis / Supercard
 * Lite read path and the command routines).
 *
 * Copyright (C) 2024 David Guillen Fandos <david@davidgf.net>
 *
 * This program is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * The slot must be the ARM9's with a 10 cycle first access (EXMEMCNT
 * bits 2-3 = 0): the same ~300ns / ~180ns as the firmware's GBA WAITCNT
 * 0x40c0, which the SuperChis needs.
 */

.syntax unified
.text
.align 4
.arm

#define SC_WRITE_REGISTER_8     0x09000000
#define SC_READ_REGISTER_16     0x09100000
#define SCLITE_DATA_REGISTER32  0x09200000
#define SC_RDWR_COMMAND         0x09800000
#define SD_DATA0                0x0100

// int scsd_read_sectors(uint8_t *buffer, unsigned count, unsigned timeout)
// Reads count 512 byte sectors (the read command already sent). 0: ok, 1: timeout.
.global scsd_read_sectors
.type scsd_read_sectors,function
scsd_read_sectors:
  push {r2, r4-r11}
  ldr r5, =SCLITE_DATA_REGISTER32

  tst r0, #3
  bne 5f

1:
  // wait for the start bit on DAT0
  ldr r4, =SC_READ_REGISTER_16
  ldr r2, [sp]
  2:
    subs r2, r2, #1
    moveq r0, #1
    beq 3f
    ldrh r3, [r4]
    tst r3, #(SD_DATA0)
  bne 2b

  ldrh r2, [r5]       // discard the first 32 bits

  .rept 16
    ldmia r5, {r2, r3, r6, r7, r8, r9, r10, r11}
    stmia r0!, {r2, r3, r6, r7, r8, r9, r10, r11}
  .endr

  ldmia r5, {r2, r3}  // CRC
  ldrh r2, [r4]       // final clock

  subs r1, r1, #1
  bne 1b

  mov r0, #0
3:
  pop {r2, r4-r11}
  bx lr

  // unaligned buffer
5:
  ldr r4, =SC_READ_REGISTER_16
  ldr r2, [sp]
  2:
    subs r2, r2, #1
    moveq r0, #1
    beq 3b
    ldrh r3, [r4]
    tst r3, #(SD_DATA0)
  bne 2b

  ldrh r2, [r5]

  mov r6, #(512 / 8)
  2:
    ldmia r5, {r2, r3}
    strb r2, [r0], #1
    lsr r2, #8
    strb r2, [r0], #1
    lsr r2, #8
    strb r2, [r0], #1
    lsr r2, #8
    strb r2, [r0], #1
    strb r3, [r0], #1
    lsr r3, #8
    strb r3, [r0], #1
    lsr r3, #8
    strb r3, [r0], #1
    lsr r3, #8
    strb r3, [r0], #1
    subs r6, r6, #1
    bne 2b

  ldmia r5, {r2, r3}
  ldrh r2, [r4]

  subs r1, r1, #1
  bne 5b

  mov r0, #0
  pop {r2, r4-r11}
  bx lr

// void scsd_empty_clocks(unsigned count)
.global scsd_empty_clocks
.type scsd_empty_clocks,function
scsd_empty_clocks:
  ldr r1, =SC_RDWR_COMMAND
  1:
    ldrh r2, [r1]
    subs r0, r0, #1
    bne 1b
  bx lr

// bool scsd_wait_cmd_idle(unsigned timeout): CMD line (bit 0) high
.global scsd_wait_cmd_idle
.type scsd_wait_cmd_idle,function
scsd_wait_cmd_idle:
  ldr r1, =SC_RDWR_COMMAND
  1:
    ldrh r2, [r1]
    tst r2, #1
    movne r0, #1
    bxne lr
    subs r0, r0, #1
    bne 1b
  mov r0, #0
  bx lr

// bool scsd_wait_dat0_idle(unsigned timeout): DAT0 high (not busy)
.global scsd_wait_dat0_idle
.type scsd_wait_dat0_idle,function
scsd_wait_dat0_idle:
  ldr r1, =SC_WRITE_REGISTER_8
  1:
    ldrh r2, [r1]
    tst r2, #(SD_DATA0)
    movne r0, #1
    bxne lr
    subs r0, r0, #1
    bne 1b
  mov r0, #0
  bx lr

// bool scsd_receive_response(uint8_t *buffer, unsigned size, unsigned timeout)
// Waits for the start bit, then shifts in size bytes (buffer may be NULL).
.global scsd_receive_response
.type scsd_receive_response,function
scsd_receive_response:
  push {r4-r6}
  ldr r4, =SC_RDWR_COMMAND
  mov r5, #0
  1:
    ldrh r3, [r4]
    tst r3, #1
    beq 4f             // start bit (0): its byte's other 7 bits follow
    subs r2, r2, #1
    bne 1b
  mov r0, #0
  pop {r4-r6}
  bx lr

3:
  mov r6, #8
  b 6f
4:
  mov r6, #7
6:
    ldrh r3, [r4]
    and r3, r3, #1
    orr r5, r3, r5, lsl #1
    subs r6, r6, #1
    bne 6b

  cmp r0, #0
  strbne r5, [r0], #1
  mov r5, #0
  subs r1, r1, #1
  bne 3b

  mov r0, #1
  pop {r4-r6}
  bx lr

// void scsd_send_command(const uint8_t *buffer, unsigned size): MSB first on bit 7
.global scsd_send_command
.type scsd_send_command,function
scsd_send_command:
  ldr r3, =SC_RDWR_COMMAND
  1:
    ldrb r2, [r0], #1
    .rept 8
      strh r2, [r3]
      lsl r2, r2, #1
    .endr
    subs r1, r1, #1
    bne 1b
  bx lr

// unsigned scsd_write_block(const uint8_t *buffer, const uint8_t *crc8)
// Sends one 512 byte data block on the 4 DAT lines (start bit, data, the 8
// CRC bytes, end bit) and returns the card's 4 bit status ("0.010.1" = 5:
// accepted). The caller waits for DAT0 (busy) afterwards.
.global scsd_write_block
.type scsd_write_block,function
scsd_write_block:
  push {r4-r6}
  ldr r6, =SC_WRITE_REGISTER_8
  mov r4, r0

  // idle clocks, then the start bit (all four lines low for one clock)
  mov r3, #0
  mvn r2, #0
  str r2, [r6]
  str r2, [r6]
  str r2, [r6]
  strh r2, [r6]
  strh r3, [r6]

  // a 32 bit store is two bus writes: high nibble, then low nibble
  mov r5, #(512 / 16)
  1:
    .rept 16
      ldrb r2, [r4], #1
      str r2, [r6]
    .endr
    subs r5, r5, #1
    bne 1b

  .set i, 0
  .rept 8
    ldrb r2, [r1, #(i)]
    str r2, [r6]
    .set i, i+1
  .endr

  // end bit, then the status token on DAT0
  mvn r2, #0
  strh r2, [r6]
  strh r2, [r6]
  strh r2, [r6]
  strh r2, [r6]

  mov r0, #0
  .rept 4
    lsl r0, r0, #1
    ldrh r2, [r6]
    tst r2, #(SD_DATA0)
    orrne r0, r0, #1
  .endr

  .rept 4
    ldr r2, [r6]
  .endr

  pop {r4-r6}
  bx lr

.pool
