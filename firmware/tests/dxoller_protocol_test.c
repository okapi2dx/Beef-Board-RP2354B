#include "../src/dxoller/protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t boot[16] = {7,8,12,67,54,87,89,54,32,12,9,0,0,0,0,0};
static unsigned writes, reads;
static uint16_t storage[25];
static int read_settings(void *context, uint16_t words[25]) {
  assert(context == storage); ++reads; memcpy(words,storage,sizeof(storage)); return 1;
}
static int write_settings(void *context, const uint16_t words[25]) {
  assert(context == storage);
  for (unsigned i=0;i<25;++i) if(words[i]>1000) return 0;
  ++writes; memcpy(storage,words,sizeof(storage)); return 1;
}
static void seal(uint8_t p[64]) { p[63] = dx_checksum(p+1,p[0]); }
static void crypt(uint8_t p[64], const uint8_t key[16], int decrypt) {
  struct AES_ctx aes; AES_init_ctx(&aes,key);
  for (int n=0;n<64;n+=16)
    if (decrypt) AES_ECB_decrypt(&aes,p+n); else AES_ECB_encrypt(&aes,p+n);
}
int main(void) {
  dx_session session, saved;
  uint8_t req[64]={0}, reply[64], decoded[64], key[16];
  dx_session_reset(&session);
  assert(sizeof(session) == 177);
  for (int n=0;n<16;++n) key[n]=(uint8_t)n;
  memset(reply,0xa5,sizeof(reply));
  assert(dx_readonly_exchange(&session,req,65,"test",reply)==DX_BAD_SIZE);
  assert(!session.established && reply[0]==0xa5);
  req[0]=18;req[1]=1;req[2]=0xb7;memcpy(req+3,key,16);
  struct AES_ctx aes;AES_init_ctx(&aes,boot);AES_ECB_encrypt(&aes,key);seal(req);
  req[63]^=1;
  assert(dx_readonly_exchange(&session,req,64,"test",reply)==DX_NO_SESSION);
  assert(!session.established && reply[0]==0xa5);
  req[63]^=1;
  assert(dx_readonly_exchange(&session,req,64,"test",reply)==DX_OK);
  crypt(reply,key,1);
  assert(reply[0]==2 && reply[1]==1 && reply[2]==0xb7);
  assert(reply[63]==dx_checksum(reply+1,reply[0]));
  saved=session;
  assert(dx_readonly_exchange(&session,req,64,"test",reply)==DX_OK);
  assert(memcmp(&session,&saved,sizeof(session))==0);
  memset(req,0,64);req[0]=2;req[1]=2;req[2]=0x42;seal(req);crypt(req,key,0);
  assert(dx_readonly_exchange(&session,req,64,"Beefboard AT90USB1286",reply)==DX_OK);
  crypt(reply,key,1);
  assert(reply[1]==2 && reply[2]==0x42);
  assert(memcmp(reply+3,"Beefboard AT90USB1286",20)==0);
  /* Failures leave session, reply and decoded destination unchanged. */
  memset(decoded,0x96,64);req[0]^=1;
  assert(dx_decode(&session,req,64,decoded)!=DX_OK && decoded[0]==0x96);
  for (unsigned n=0;n<=255;++n) {
    if(n==1 || n==2 || n==0x15) continue;
    memset(req,0,64);req[0]=2;req[1]=(uint8_t)n;req[2]=0x32;seal(req);crypt(req,key,0);
    memset(reply,0xa5,64);
    assert(dx_readonly_exchange(&session,req,64,"test",reply)==DX_UNSUPPORTED);
    assert(memcmp(&session,&saved,sizeof(session))==0 && reply[0]==0xa5);
  }
  for (unsigned n=0;n<=255;++n) {
    if(n>=2 && n<=62) continue;
    memset(req,0,64);req[0]=(uint8_t)n;req[1]=2;crypt(req,key,0);
    assert(dx_decode(&session,req,64,decoded)==DX_BAD_LENGTH);
  }
  uint16_t words[25];memset(req,0,64);req[0]=53;req[1]=0x0e;req[3]=1;
  for(int n=0;n<25;++n) {req[4+2*n]=(uint8_t)n;req[5+2*n]=(uint8_t)(n+1);}
  seal(req);assert(dx_config_words(req,words)==DX_OK);
  for(int n=0;n<25;++n) assert(words[n]==(unsigned)(n+256*(n+1)));
  req[0]=52;seal(req);assert(dx_config_words(req,words)==DX_BAD_LENGTH);
  req[63]^=1;assert(dx_config_words(req,words)==DX_BAD_CHECKSUM);
  dx_settings_backend backend={storage,read_settings,write_settings};
  memset(req,0,64);req[0]=53;req[1]=0x0e;req[2]=0x81;req[3]=1;
  for(int n=0;n<25;++n)req[4+2*n]=(uint8_t)n;
  seal(req);crypt(req,key,0);
  assert(dx_settings_exchange(&session,req,64,&backend,reply)==DX_OK);
  crypt(reply,key,1);
  assert(reply[0]==3 && reply[1]==0x0e && reply[2]==0x81 && reply[3]==1 && writes==1);
  memset(req,0,64);req[0]=3;req[1]=0x0e;req[3]=0;seal(req);crypt(req,key,0);
  assert(dx_settings_exchange(&session,req,64,&backend,reply)==DX_OK);
  crypt(reply,key,1);assert(reply[0]==53 && reply[3]==0 && reads==1);
  for(int n=0;n<25;++n)assert(reply[4+2*n]==n && reply[5+2*n]==0);
  /* Reject whole transaction if even the last word fails backend validation. */
  memset(req,0,64);req[0]=53;req[1]=0x0e;req[3]=1;req[53]=0xff;
  seal(req);crypt(req,key,0);
  assert(dx_settings_exchange(&session,req,64,&backend,reply)==DX_OK);
  crypt(reply,key,1);assert(reply[1]==5 && reply[3]==1 && writes==1);
  for(int n=0;n<25;++n)assert(storage[n]==n);
  /* Every other command, including native update/reset, has no backend access. */
  for(unsigned n=0;n<=255;++n) {
    if(n==1 || n==0x0e || n==0x15)continue;
    memset(req,0,64);req[0]=2;req[1]=(uint8_t)n;req[2]=0x93;seal(req);crypt(req,key,0);
    assert(dx_settings_exchange(&session,req,64,&backend,reply)==DX_OK);
    crypt(reply,key,1);
    assert(reply[0]==3 && reply[1]==5 && reply[2]==0x93 && reply[3]==1);
    assert(reply[63]==dx_checksum(reply+1,reply[0]) && writes==1 && reads==1);
  }
  /* New handle/new seed can reconnect without a USB power cycle. */
  memset(req,0,64);req[0]=18;req[1]=1;req[2]=0xa7;
  memset(req+3,0x5a,16);seal(req);
  assert(dx_readonly_exchange(&session,req,64,"test",reply)==DX_OK);
  memset(key,0x5a,16);AES_init_ctx(&aes,boot);AES_ECB_encrypt(&aes,key);
  crypt(reply,key,1);
  assert(reply[0]==2 && reply[1]==1 && reply[2]==0xa7);
  memset(req,0,64);req[0]=2;req[1]=2;req[2]=0x18;seal(req);crypt(req,key,0);
  assert(dx_readonly_exchange(&session,req,64,"test",reply)==DX_OK);
  crypt(reply,key,1);assert(reply[1]==2 && memcmp(reply+3,"test",4)==0);
  dx_session_reset(&session);assert(!session.established);
  puts("DXOLLER protocol: handshake, identity, malformed frames, write/update rejection PASS");
  return 0;
}
