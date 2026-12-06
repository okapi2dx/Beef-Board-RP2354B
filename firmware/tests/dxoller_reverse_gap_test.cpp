#include "../src/dxoller/reverse_gap.h"
#include <assert.h>
int main() {
 DxReverseGap g;
 assert(g.update(1,0,8)==1);
 assert(g.update(1,1,8)==1);
 assert(g.update(-1,2,8)==0);
 assert(g.update(-1,9,8)==0);
 assert(g.update(-1,10,8)==-1);
 assert(g.update(1,11,8)==0);
 assert(g.update(0,12,8)==0);
 assert(g.update(0,19,8)==1);
 assert(g.update(0,20,8)==0);
 assert(g.update(1,20,8)==1);
 g.reset();assert(g.update(-1,0xfffffffcu,8)==-1);
 assert(g.update(1,0xfffffffdu,8)==0);
 assert(g.update(1,4,8)==0);assert(g.update(1,5,8)==1);
 g.reset();assert(g.update(1,0,8)==1);
 assert(g.update(-1,1,8)==0);assert(g.update(0,2,8)==0);
 assert(g.update(0,9,8)==-1);assert(g.update(0,10,8)==0);
 g.reset();assert(g.update(1,0,0)==1);assert(g.update(-1,0,0)==-1);
 assert(g.update(0,0,0)==0);
}
