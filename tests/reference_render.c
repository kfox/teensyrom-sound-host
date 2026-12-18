/* SPDX-License-Identifier: MIT
 *
 * Plays "<sample> <register> <value>" lines, in order, straight into emu8950
 * and writes <samples> of s16 PCM:  reference_render <samples> <out.pcm> */
#include <stdio.h>
#include <stdlib.h>

#include "emu8950.h"

enum { SAMPLE_RATE = 3579545 / 72, CHIP_YM3526 = 1 };

int main(int argc, char **argv)
{
   unsigned long At;
   unsigned Register, Value;
   if (argc != 3) return 2;

   FILE *Out = fopen(argv[2], "wb");
   OPL *Chip = OPL_new(SAMPLE_RATE * 72, SAMPLE_RATE);
   OPL_setChipType(Chip, CHIP_YM3526);

   int Pending = scanf("%lu %u %u", &At, &Register, &Value) == 3;
   for (unsigned long Sample = 0; Sample < strtoul(argv[1], NULL, 0); Sample++)
   {
      while (Pending && At <= Sample)
      {
         OPL_writeReg(Chip, Register, Value);
         Pending = scanf("%lu %u %u", &At, &Register, &Value) == 3;
      }
      const int16_t Level = OPL_calc(Chip);
      fwrite(&Level, sizeof Level, 1, Out);
   }
   return fclose(Out);
}
