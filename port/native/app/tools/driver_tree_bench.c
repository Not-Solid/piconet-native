/* driver_tree_bench.c: the tree's cost a frame, the drawing stubbed (a lobby-sized page: 52 nodes, 40 hit regions),
 * with the driver off and on. gcc -std=gnu17 -O2 -Iapp -Imenu app/tools/driver_tree_bench.c menu/menu_tree.c
 * app/app_driver_proto.c app/app_sha1.c -lm (from port/native). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "menu_tree.h"
int menu_gx_mask_pass; static unsigned s_d;
uint32_t menu_gx_efb_width(void){return 640;} uint32_t menu_gx_efb_height(void){return 480;}
unsigned menu_gx_drawing(void){return s_d;}
int menu_gx_hits_drawn(void){return 40;}
int menu_gx_hit_drawn(int i,int*id,float b[4]){*id=100+i;b[0]=0;b[1]=i*10;b[2]=300;b[3]=i*10+9;return 1;}
int menu_gx_screen_box(float a,float b,float c,float d,float x[4]){x[0]=a;x[1]=b;x[2]=c;x[3]=d;return 1;}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static void frame(uint64_t f,int on){
  menu_tree_on=on; s_d++; menu_tree_drawing();
  mt_page("lobby",0); mt_push("lobby",MT_PAGE,NULL,0,0);
  for(int k=0;k<10;k++){ mt_node(mt_k("fact%d",k),MT_TEXT,"STATS",0,0,"GX Unleashed"); mt_rect(0,k,100,k+9);}
  mt_push("roster",MT_LIST,NULL,0,0); mt_list(30,0);
  for(int k=0;k<30;k++){ mt_node(mt_k("%d",k+1),MT_SLOT,k?NULL:"RACER",100+k,MT_IF(k==0,MT_CHECKED),mt_k("%d",k+1)); }
  mt_pop();
  for(int k=0;k<10;k++){ mt_node(mt_k("b%d",k),MT_BUTTON,"Leave",130+k,0,NULL);} 
  mt_pop(); menu_tree_frame(f);
}
int main(void){
  for(int on=0;on<2;on++){ double t0=now(); for(int i=0;i<20000;i++) frame(i,on); double t=now()-t0;
    int un; int n=menu_tree_nodes(&un); printf("driver %s: %.2f us a frame (%d nodes, %d unnamed)\n", on?"on":"off", t/20000*1e6, n, un);}
  return 0;}
