/*  PCSX2 - PS2 Emulator for PCs
 *  Copyright (C) 2002-2010  PCSX2 Dev Team
 *
 *  PCSX2 is free software: you can redistribute it and/or modify it under the terms
 *  of the GNU Lesser General Public License as published by the Free Software Found-
 *  ation, either version 3 of the License, or (at your option) any later version.
 *
 *  PCSX2 is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 *  without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
 *  PURPOSE.  See the GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along with PCSX2.
 *  If not, see <http://www.gnu.org/licenses/>.
 */

/* This module contains code shared by both the dynarec and interpreter versions */
/* of the VU0 micro. */

#include "Common.h"
#include "Profiler.h"
#include "VUmicro.h"
#include "ps2/HwInternal.h"

/* This is called by the COP2 as per the CTC instruction */
void vu1ResetRegs(void)
{
	vuRegs[0].VI[REG_VPU_STAT].UL &= ~0xff00; /* stop vu1 */
	vuRegs[0].VI[REG_FBRST].UL &= ~0xff00; /* stop vu1 */
	vif1Regs.stat.VEW = false;
}

void vu1Finish(bool add_cycles)
{
	u64 vu1cycles;
	if (EMU_THREAD_VU1)
	{
		if (EMU_INSTANT_VU1 || add_cycles)
			mtvu_wait_vu();
		mtvu_get_changes();
		return;
	}
	vu1cycles = vuRegs[1].cycle;
	if(vuRegs[0].VI[REG_VPU_STAT].UL & 0x100)
		CpuVU1->Execute(vu1RunCycles);
	if (vuRegs[0].VI[REG_VPU_STAT].UL & 0x100)
		vuRegs[0].VI[REG_VPU_STAT].UL &= ~0x100;
	if (add_cycles)
		cpuRegs.cycle += vuRegs[1].cycle - vu1cycles;
}

#include <libretro.h>
extern retro_log_printf_t log_cb;
unsigned long s2_vu1_runs;
extern u32 s2_run_hash;
extern unsigned long s2_run_bytes;
unsigned s2_frames;
static u32 s2_prev_addr;
static unsigned s2_logged;
static int s2_dumped_mem;
void vu1ExecMicro(u32 addr)
{
	s2_vu1_runs++;
	/* The first VU1 runs from frame 480 on, each with what it kicked to the GS */
	if (s2_frames >= 480 && s2_logged < 200)
	{
		log_cb(RETRO_LOG_INFO, "S2RUN %u frame %u: VU1 at %04x kicked %lu bytes, hash %08x\n",
			s2_logged, s2_frames, s2_prev_addr, s2_run_bytes, s2_run_hash);
		s2_logged++;
	}
	/* Once, at the first run from frame 480 on: the VU1 program, its
	 * start and the data memory, 16 bytes a line */
	if (s2_frames >= 480 && !s2_dumped_mem)
	{
		u32 i;
		const u32 *m = (const u32 *)vuRegs[1].Micro, *d = (const u32 *)vuRegs[1].Mem;
		s2_dumped_mem = 1;
		log_cb(RETRO_LOG_INFO, "S2START addr %08x TPC %04x\n", addr, vuRegs[1].VI[REG_TPC].UL);
		for (i = 0; i < 0x4000 / 4; i += 4)
			log_cb(RETRO_LOG_INFO, "S2MICRO %04x: %08x %08x %08x %08x\n", i * 4, m[i], m[i + 1], m[i + 2], m[i + 3]);
		for (i = 0; i < 0x4000 / 4; i += 4)
			log_cb(RETRO_LOG_INFO, "S2MEM %04x: %08x %08x %08x %08x\n", i * 4, d[i], d[i + 1], d[i + 2], d[i + 3]);
	}
	s2_prev_addr = addr;
	s2_run_hash = 2166136261u;
	s2_run_bytes = 0;
	const int prof = PROFILE_ZONE_BEGIN(ZONE_VU1);
	if (EMU_THREAD_VU1)
	{
		vuRegs[0].VI[REG_VPU_STAT].UL &= ~0xFF00;
		/* Okay this is a little bit of a hack, but with good reason. */
		/* Most of the time with MTVU we want to pretend the VU has finished quickly as to gain the benefit from running another thread */
		/* however with T-Bit games when the T-Bit is enabled, it needs to wait in case a T-Bit happens, so we need to set "Busy" */
		/* We shouldn't do this all the time as it negates the extra thread and causes games like Ratchet & Clank to be no faster. */
		/* if (vuRegs[0].VI[REG_FBRST].UL & 0x800) */
		/* { */
		/* vuRegs[0].VI[REG_VPU_STAT].UL |= 0x0100; */
		/* } */
		/* Update 25/06/2022: Disabled this for now, let games YOLO it, if it breaks MTVU, disable MTVU (it doesn't work properly anyway) - Refraction */
		mtvu_execute_vu(addr, vif1Regs.top, vif1Regs.itop, vuRegs[0].VI[REG_FBRST].UL);
		PROFILE_ZONE_END(ZONE_VU1, prof);
		return;
	}
	vu1Finish(false);

	vuRegs[1].cycle = cpuRegs.cycle;
	vuRegs[0].VI[REG_VPU_STAT].UL &= ~0xFF00;
	vuRegs[0].VI[REG_VPU_STAT].UL |=  0x0100;
	if ((s32)addr != -1) vuRegs[1].VI[REG_TPC].UL = addr & 0x7FF;

	CpuVU1->SetStartPC(vuRegs[1].VI[REG_TPC].UL << 3);
	if (!EMU_INSTANT_VU1)
		vucpu_execute_block(CpuVU1, 1);
	else
		CpuVU1->Execute(vu1RunCycles);
	PROFILE_ZONE_END(ZONE_VU1, prof);
}
