// Patch only the affected glyph ranges in the matched US text block.
// Positions count converted 16-bit glyphs. Keep the line terminators
// and use the remaining words of a record directly from guest memory.
static unsigned prompt_hash(unsigned addr,unsigned n){
 unsigned h=0;
 for(unsigned i=0;i<n;i++)h=h*31+H(addr+2*i);
 return h;
}
void stock_prompt(unsigned index,unsigned addr,unsigned bytes){
 if(!kun.on)return;
 switch(index){
 case 0: // RP_1_A
  if(bytes<56||prompt_hash(addr+54,1)!=0x83u)return;
  SH(addr+54,117);
  break;
 case 32: // P_EX_1_H
  if(bytes<174||prompt_hash(addr+172,1)!=0x6au)return;
  SH(addr+172,107);
  break;
 case 68: // E_BD_3_H
  if(bytes<42||prompt_hash(addr+40,1)!=0x6bu)return;
  SH(addr+40,106);
  break;
 case 98: // RP_14_A
  if(bytes<134||prompt_hash(addr+50,42)!=0xe0ff636du)return;
  SH(addr+50,117);
  SH(addr+132,106);
  break;
 case 99: // RP_13_A
  if(bytes<302||prompt_hash(addr+2,150)!=0xf7a4afddu)return;
  SH(addr+2,104);
  {const uint16_t glyphs[]={117,136,137,151};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+10+j*2,glyphs[j]);}
  memmove(PTR(addr+18),PTR(addr+24),100);
  {const uint16_t glyphs[]={47,40,41,55,66,54};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+118+j*2,glyphs[j]);}
  memmove(PTR(addr+130),PTR(addr+142),160);
  break;
 case 123: // P_HG_3_H
  if(bytes<384||prompt_hash(addr+300,42)!=0xd2cfc56du)return;
  {const uint16_t glyphs[]={30,54,40,66,55,43,40,66,149,140,138,139,151,66,150,151,140,134,142,66,55,50,66,43,40,47,51};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+300+j*2,glyphs[j]);}
  memmove(PTR(addr+354),PTR(addr+362),22);
  break;
 case 174: // HG_13_A
  if(bytes<132||prompt_hash(addr+130,1)!=0x83u)return;
  SH(addr+130,117);
  break;
 case 182: // GC_5_A
  if(bytes<214||prompt_hash(addr+74,70)!=0x3c37df4cu)return;
  SH(addr+74,117);
  {const uint16_t glyphs[]={58,44,55,43,66,55,43,40,4094,149,140,138,139,151,66,150,151,140,134,142};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+158+j*2,glyphs[j]);}
  memmove(PTR(addr+198),PTR(addr+208),6);
  break;
 case 198: // GC_4_A
  if(bytes<164||prompt_hash(addr+48,58)!=0x21730448u)return;
  SH(addr+48,117);
  SH(addr+162,117);
  break;
 case 207: // P_RP_1_H
  if(bytes<130||prompt_hash(addr+128,1)!=0x83u)return;
  SH(addr+128,117);
  break;
 case 231: // E_HG_1_H
  if(bytes<36||prompt_hash(addr+34,1)!=0x6au)return;
  SH(addr+34,107);
  break;
 case 274: // GC_1_A
  if(bytes<140||prompt_hash(addr+138,1)!=0x6bu)return;
  SH(addr+138,106);
  break;
 case 275: // HG_1_A
  if(bytes<214||prompt_hash(addr+2,106)!=0xf54f976fu)return;
  SH(addr+2,102);
  {const uint16_t glyphs[]={117,136,137,151};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+10+j*2,glyphs[j]);}
  memmove(PTR(addr+18),PTR(addr+24),42);
  {const uint16_t glyphs[]={47,40,41,55,66,54};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+60+j*2,glyphs[j]);}
  memmove(PTR(addr+72),PTR(addr+84),130);
  break;
 case 306: // S_OPEN
  if(bytes<14||prompt_hash(addr+12,1)!=0x6bu)return;
  SH(addr+12,106);
  break;
 case 325: // E_RP_1_H
  if(bytes<146||prompt_hash(addr+144,1)!=0x83u)return;
  SH(addr+144,117);
  break;
 case 329: // E_GC_1_H
  if(bytes<216||prompt_hash(addr+214,1)!=0x6bu)return;
  SH(addr+214,106);
  break;
 case 363: // RP_4_A
  if(bytes<256||prompt_hash(addr+244,6)!=0xba5023bbu)return;
  SH(addr+244,106);
  SH(addr+254,117);
  break;
 case 378: // RP_3_A
  if(bytes<328||prompt_hash(addr+2,163)!=0xa4d9aa0fu)return;
  {const uint16_t glyphs[]={82,0,160,66,108,132,144,136,149,132,66,108,146,145,151,149,146,143};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+2+j*2,glyphs[j]);}
  memmove(PTR(addr+38),PTR(addr+52),24);
  {const uint16_t glyphs[]={149,140,138,139,151,66,150,151,140,134,142};
   for(unsigned j=0;j<sizeof glyphs/2;j++)SH(addr+62+j*2,glyphs[j]);}
  memmove(PTR(addr+84),PTR(addr+94),234);
  break;
 default:return;
 }
 ++prompt_edits;
}
