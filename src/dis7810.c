/* hgmemu - uPD78C11 disassembler, for traces and the debugger (tools/dis7810.py is the
 * same table in Python, used for studying the ROMs) */
#include <stdio.h>
#include <string.h>
#include "upd7810.h"

static const char *const R[8] = { "V", "A", "B", "C", "D", "E", "H", "L" };
static const char *const R1[8] = { "EAH", "EAL", "B", "C", "D", "E", "H", "L" };
static const char *const R2[4] = { "?", "A", "B", "C" };
static const char *const RP[5] = { "SP", "B", "D", "H", "EA" };
static const char *const RP1[5] = { "V", "B", "D", "H", "EA" };
static const char *const RP3[4] = { "?", "B", "D", "H" };
static const char *const RPA[16] = { NULL, "(B)", "(D)", "(H)", "(D+)", "(H+)", "(D-)", "(H-)",
	NULL, NULL, NULL, "(D+%02Xh)", "(H+A)", "(H+B)", "(H+EA)", "(H+%02Xh)" };
static const char *const RPA3[16] = { NULL, NULL, "(D)", "(H)", "(D++)", "(H++)", NULL, NULL,
	NULL, NULL, NULL, "(D+%02Xh)", "(H+A)", "(H+B)", "(H+EA)", "(H+%02Xh)" };
static const char *const SR[41] = {
	[0] = "PA", [1] = "PB", [2] = "PC", [3] = "PD", [5] = "PF", [6] = "MKH", [7] = "MKL",
	[8] = "ANM", [9] = "SMH", [10] = "SML", [11] = "EOM", [12] = "ETMM", [13] = "TMM",
	[16] = "MM", [17] = "MCC", [18] = "MA", [19] = "MB", [20] = "MC", [23] = "MF",
	[24] = "TXB", [25] = "RXB", [26] = "TM0", [27] = "TM1", [32] = "CR0", [33] = "CR1",
	[34] = "CR2", [35] = "CR3", [40] = "ZCM" };
static const char *const IRF[21] = { "NMI", "FT0", "FT1", "F1", "F2", "FE0", "FE1", "FEIN",
	"FAD", "FSR", "FST", "ER", "OV", NULL, NULL, NULL, "AN4", "AN5", "AN6", "AN7", "SB" };
/* the 4-bit operation field shared by the ALU forms; 0 is a move */
static const char *const ALU[16] = { NULL, "ANA", "XRA", "ORA", "ADDNC", "GTA", "SUBNB", "LTA",
	"ADD", "ONA", "ADC", "OFFA", "SUB", "NEA", "SBB", "EQA" };
static const char *const IMM[16] = { "MVI", "ANI", "XRI", "ORI", "ADINC", "GTI", "SUINB", "LTI",
	"ADI", "ONI", "ACI", "OFFI", "SUI", "NEI", "SBI", "EQI" };
static const char *const D16[16] = { NULL, "DAN", "DXR", "DOR", "DADDNC", "DGT", "DSUBNB", "DLT",
	"DADD", "DON", "DADC", "DOFF", "DSUB", "DNE", "DSBB", "DEQ" };

int upd_disasm(uint8_t (*peek)(void *ctx, uint16_t addr), void *ctx, uint16_t pc, char *out, int n)
{
	uint8_t b[4];
	for (int i = 0; i < 4; i++)
		b[i] = peek(ctx, (uint16_t)(pc + i));
	const uint8_t op = b[0];
	const uint16_t w1 = (uint16_t)(b[1] | b[2] << 8), w2 = (uint16_t)(b[2] | b[3] << 8);
	char t[40];
	int len = 1;
	snprintf(out, (size_t)n, "DB %02Xh", op);

#define OUT(l, ...) do { len = (l); snprintf(out, (size_t)n, __VA_ARGS__); return len; } while (0)
	switch (op)
	{
	case 0x00: OUT(1, "NOP");
	case 0x01: OUT(2, "LDAW %02Xh", b[1]);
	case 0x10: OUT(1, "EXA");
	case 0x11: OUT(1, "EXX");
	case 0x20: OUT(2, "INRW %02Xh", b[1]);
	case 0x30: OUT(2, "DCRW %02Xh", b[1]);
	case 0x21: OUT(1, "JB");
	case 0x31: OUT(1, "BLOCK");
	case 0x40: OUT(3, "CALL %04Xh", w1);
	case 0x50: OUT(1, "EXH");
	case 0x54: OUT(3, "JMP %04Xh", w1);
	case 0x61: OUT(1, "DAA");
	case 0x62: OUT(1, "RETI");
	case 0x63: OUT(2, "STAW %02Xh", b[1]);
	case 0x71: OUT(3, "MVIW %02Xh,%02Xh", b[1], b[2]);
	case 0x72: OUT(1, "SOFTI");
	case 0xA8: OUT(1, "INX EA");
	case 0xA9: OUT(1, "DCX EA");
	case 0xAA: OUT(1, "EI");
	case 0xBA: OUT(1, "DI");
	case 0xB8: OUT(1, "RET");
	case 0xB9: OUT(1, "RETS");
	case 0x4E: case 0x4F:
	{
		int d = (op & 1) << 8 | b[1];
		if (d & 0x100)
			d -= 0x200;
		OUT(2, "JRE %04Xh", (uint16_t)(pc + 2 + d));
	}
	}
	if ((op & 0xCF) == 0x02) OUT(1, "INX %s", RP[op >> 4]);
	if ((op & 0xCF) == 0x03) OUT(1, "DCX %s", RP[op >> 4]);
	if ((op & 0x8F) == 0x04 && op >> 4 <= 4) OUT(3, "LXI %s,%04Xh", RP[op >> 4], w1);
	if ((op & 0x8F) == 0x05) OUT(3, "%sW %02Xh,%02Xh", IMM[(op >> 4) << 1 | 1], b[1], b[2]);
	if ((op & 0x8E) == 0x06 && op != 0x06) OUT(2, "%s A,%02Xh", IMM[(op >> 4) << 1 | (op & 1)], b[1]);
	if (op >= 0x08 && op <= 0x0F) OUT(1, "MOV A,%s", R1[op & 7]);
	if (op >= 0x18 && op <= 0x1F) OUT(1, "MOV %s,A", R1[op & 7]);
	if (op >= 0x41 && op <= 0x43) OUT(1, "INR %s", R2[op & 3]);
	if (op >= 0x51 && op <= 0x53) OUT(1, "DCR %s", R2[op & 3]);
	if (op >= 0x49 && op <= 0x4B) OUT(2, "MVIX %s,%02Xh", RPA[op & 3], b[1]);
	if (op >= 0x58 && op <= 0x5F) OUT(2, "BIT %d,%02Xh", op & 7, b[1]);
	if (op >= 0x68 && op <= 0x6F) OUT(2, "MVI %s,%02Xh", R[op & 7], b[1]);
	if (op >= 0x78 && op <= 0x7F) OUT(2, "CALF %04Xh", 0x0800 | (op & 7) << 8 | b[1]);
	if (op >= 0x80 && op <= 0x9F) OUT(1, "CALT %02Xh", 0x80 + 2 * (op & 0x1F));
	if (op >= 0xA0 && op <= 0xA4) OUT(1, "POP %s", RP1[op & 7]);
	if (op >= 0xB0 && op <= 0xB4) OUT(1, "PUSH %s", RP1[op & 7]);
	if (op >= 0xA5 && op <= 0xA7) OUT(1, "DMOV EA,%s", RP3[op & 3]);
	if (op >= 0xB5 && op <= 0xB7) OUT(1, "DMOV %s,EA", RP3[op & 3]);
	if (op >= 0xC0)
	{
		int d = op & 0x3F;
		if (d & 0x20)
			d -= 0x40;
		OUT(1, "JR %04Xh", (uint16_t)(pc + 1 + d));
	}
	if ((op & 0x78) == 0x28 || (op & 0x78) == 0x38)
	{
		const int code = (op >> 4 & 8) | (op & 7);
		if (RPA[code])
		{
			snprintf(t, sizeof(t), RPA[code], b[1]);
			OUT(code == 11 || code == 15 ? 2 : 1, "%s %s", op & 0x10 ? "STAX" : "LDAX", t);
		}
	}

	const uint8_t b1 = b[1];
	switch (op)
	{
	case 0x48:
		switch (b1)
		{
		case 0x0A: OUT(2, "SK CY");
		case 0x0B: OUT(2, "SK HC");
		case 0x0C: OUT(2, "SK Z");
		case 0x1A: OUT(2, "SKN CY");
		case 0x1B: OUT(2, "SKN HC");
		case 0x1C: OUT(2, "SKN Z");
		case 0x28: OUT(2, "JEA");
		case 0x29: OUT(2, "CALB");
		case 0x2A: OUT(2, "CLC");
		case 0x2B: OUT(2, "STC");
		case 0x38: OUT(2, "RLD");
		case 0x39: OUT(2, "RRD");
		case 0x3A: OUT(2, "NEGA");
		case 0x3B: OUT(2, "HLT");
		case 0xA0: OUT(2, "DSLR EA");
		case 0xA4: OUT(2, "DSLL EA");
		case 0xA8: OUT(2, "TABLE");
		case 0xB0: OUT(2, "DRLR EA");
		case 0xB4: OUT(2, "DRLL EA");
		case 0xBB: OUT(2, "STOP");
		case 0xC0: OUT(2, "DMOV EA,ECNT");
		case 0xC1: OUT(2, "DMOV EA,ECPT");
		case 0xD2: OUT(2, "DMOV ETM0,EA");
		case 0xD3: OUT(2, "DMOV ETM1,EA");
		}
		if (b1 & 3)
		{
			static const char *const sh[16] = { "SLRC", "SLLC", NULL, NULL, NULL, NULL, NULL, NULL,
				"SLR", "SLL", NULL, "MUL", "RLR", "RLL", NULL, "DIV" };
			if (b1 < 0x40 && sh[b1 >> 2] && (b1 >> 2 != 11 || b1 >= 0x2D) && (b1 >> 2 != 15 || b1 >= 0x3D))
				OUT(2, "%s %s", sh[b1 >> 2], R2[b1 & 3]);
		}
		if (b1 >= 0x40 && b1 <= 0x54 && IRF[b1 - 0x40]) OUT(2, "SKIT %s", IRF[b1 - 0x40]);
		if (b1 >= 0x60 && b1 <= 0x74 && IRF[b1 - 0x60]) OUT(2, "SKNIT %s", IRF[b1 - 0x60]);
		if ((b1 & 0xE0) == 0x80 && RPA3[b1 & 15])
		{
			snprintf(t, sizeof(t), RPA3[b1 & 15], b[2]);
			OUT((b1 & 15) == 11 || (b1 & 15) == 15 ? 3 : 2, "%s %s", b1 & 0x10 ? "STEAX" : "LDEAX", t);
		}
		break;
	case 0x4C:
		if (b1 >= 0xC0 && SR[b1 & 0x3F]) OUT(2, "MOV A,%s", SR[b1 & 0x3F]);
		break;
	case 0x4D:
		if (b1 >= 0xC0 && SR[b1 & 0x3F]) OUT(2, "MOV %s,A", SR[b1 & 0x3F]);
		break;
	case 0x60:
		if (ALU[b1 >> 3 & 15])
		{
			if (b1 & 0x80)
				OUT(2, "%s A,%s", ALU[b1 >> 3 & 15], R[b1 & 7]);
			OUT(2, "%s %s,A", ALU[b1 >> 3 & 15], R[b1 & 7]);
		}
		break;
	case 0x64:
	{
		const int sr = (b1 >> 4 & 8) | (b1 & 7);
		if (SR[sr]) OUT(3, "%s %s,%02Xh", IMM[b1 >> 3 & 15], SR[sr], b[2]);
		break;
	}
	case 0x70:
		switch (b1)
		{
		case 0x0E: OUT(4, "SSPD %04Xh", w2);
		case 0x0F: OUT(4, "LSPD %04Xh", w2);
		case 0x1E: OUT(4, "SBCD %04Xh", w2);
		case 0x1F: OUT(4, "LBCD %04Xh", w2);
		case 0x2E: OUT(4, "SDED %04Xh", w2);
		case 0x2F: OUT(4, "LDED %04Xh", w2);
		case 0x3E: OUT(4, "SHLD %04Xh", w2);
		case 0x3F: OUT(4, "LHLD %04Xh", w2);
		case 0x41: case 0x42: case 0x43: OUT(2, "EADD EA,%s", R2[b1 & 3]);
		case 0x61: case 0x62: case 0x63: OUT(2, "ESUB EA,%s", R2[b1 & 3]);
		}
		if (b1 >= 0x68 && b1 <= 0x6F) OUT(4, "MOV %s,(%04Xh)", R[b1 & 7], w2);
		if (b1 >= 0x78 && b1 <= 0x7F) OUT(4, "MOV (%04Xh),%s", w2, R[b1 & 7]);
		if ((b1 & 0x80) && (b1 & 7) && ALU[b1 >> 3 & 15]) OUT(2, "%sX %s", ALU[b1 >> 3 & 15], RPA[b1 & 7]);
		break;
	case 0x74:
		if (!(b1 & 0x80) && (b1 >> 3 & 15)) OUT(3, "%s %s,%02Xh", IMM[b1 >> 3 & 15], R[b1 & 7], b[2]);
		if ((b1 & 0x80) && !(b1 & 7) && ALU[b1 >> 3 & 15]) OUT(3, "%sW %02Xh", ALU[b1 >> 3 & 15], b[2]);
		if ((b1 & 0x84) == 0x84 && (b1 & 3) && D16[b1 >> 3 & 15]) OUT(2, "%s EA,%s", D16[b1 >> 3 & 15], RP3[b1 & 3]);
		break;
	}
#undef OUT
	return len;
}
