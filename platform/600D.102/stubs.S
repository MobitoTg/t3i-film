/** \file
 * Entry points into the firmware image.
 *
 * These are the functions that we can call from our tasks
 * in the Canon 1.0.2 firmware for the 600d.
 *
 */
/*
 * Copyright (C) 2011 Magic Lantern Team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor,
 * Boston, MA  02110-1301, USA.
 */

#include <stub.h>

.text
// t3i-film: stripped to the stubs our code links against (architecture §13 step 3).
// Each line is copied verbatim from Magic Lantern platform/600D.102/stubs.S
// (dev @ 142472e9). Add stubs only as plat/ needs them; tools/lint-forbidden-stubs.sh
// runs on every build and rejects flash/ROM, bootflag, firmware-update and
// eventproc-by-name (call) stubs.

/** Startup **/
NSTUB(0xFF0197FC,  init_task)                               // passed as arg to create_init_task, look for dmSetup

/** Tasks **/
NSTUB(    0x1A2C,  current_task)
NSTUB(0xFF0714C4,  msleep)                                  // called from EV_GETDONE_CACHE param 0x64
NSTUB(0xFF071578,  task_create)

/** Card files (plat_file_*, plat_log_append) **/
NSTUB(0xFF1E66B4,  FIO_CloseFile)
NSTUB(0xFF1E6514,  FIO_SeekSkipFile)
NSTUB(0xFF1E6604, _FIO_WriteFile)
NSTUB(0xFF1E6EF0, _FIO_CreateDirectory)
NSTUB(0xFF1E6310, _FIO_CreateFile)
NSTUB(0xFF1E6254, _FIO_OpenFile)
NSTUB(0xFF1E74B0, _FIO_FindFirstEx)
NSTUB(0xFF1E7684,  FIO_FindClose)
NSTUB(0xFF1E75A4,  FIO_FindNextEx)
NSTUB(0xFF1E6464, _FIO_ReadFile)
NSTUB(0xFF1E63BC, _FIO_RemoveFile)
NSTUB(0xFF1E6D28, _FIO_RenameFile)

/** Properties (plat_props_start, plat_prop_set) **/
NSTUB(0xFF05B6E4, _prop_request_change)
NSTUB(0xFF05BE6C, _prop_cleanup)
NSTUB(0xFF05BD4C,  prop_register_slave)                     // called by"GUI_RegisterPropertySlave"

/** Screen **/
NSTUB(   0x1DB6C,  bmp_vram_info)

/** Button hook (plat_gui.c): replace Canon's gui_main_task, as ML's gui.c does **/
NSTUB(    0x193C,  task_dispatch_hook)
NSTUB(0xFF07E3F4,  task_trampoline)
NSTUB(0xFF02156C,  gui_main_task)                           // message at 0x30, counter at 0x0c
NSTUB(    0x1C38,  gui_main_struct)                         // in gui_main_task
NSTUB(0xFF021F78,  gui_init_end)                            // EndGuiInit
NSTUB(0xFF1F5A54,  msg_queue_receive)

/** Memory (plat_alloc: the off-screen buffer) **/
NSTUB(0xFF0723F0, _AllocateMemory)                          // "[MEM] NG AllocateMemory"

/** Palette, read-only (plat_palette.c) **/
NSTUB(   0x1C36C,  LCD_Palette)                             // in InitializeBitmapDisplayDevice, right after 0xc0f14800

/** Misc **/
NSTUB(0xFF1F94BC,  vsnprintf)
