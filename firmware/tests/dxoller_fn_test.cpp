#include "../src/dxoller/fn_tap.h"
#include <assert.h>
int main(){DxFnTap f;f.update(true,false,0);assert(!f.tap());f.update(false,false,10);assert(f.tap());
f.update(false,false,25);assert(f.tap());f.update(false,false,26);assert(!f.tap());
f.update(true,false,30);f.update(true,true,31);assert(f.dragging());f.update(false,false,40);assert(!f.tap());
f.update(true,false,0xfffffff0u);f.update(false,false,0xfffffff8u);f.update(false,false,7);assert(f.tap());f.update(false,false,8);assert(!f.tap());}
