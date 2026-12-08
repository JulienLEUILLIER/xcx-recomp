#include "mod_native_ui.h"
#include <stdatomic.h>
static atomic_flag guard=ATOMIC_FLAG_INIT;
static ModNativeUi registered;static int supported;static uint64_t epoch=1;
static atomic_uint published;
static void lock(void){while(atomic_flag_test_and_set_explicit(&guard,memory_order_acquire)){};}
static void unlock(void){atomic_flag_clear_explicit(&guard,memory_order_release);}
void mod_native_ui_reset(void){lock();registered=(ModNativeUi){0};supported=0;atomic_store(&published,0);if(epoch!=UINT64_MAX)++epoch;unlock();}
void mod_native_ui_support(int yes){lock();supported=epoch==UINT64_MAX?-1:yes;if(supported<=0)atomic_store(&published,0);unlock();}
const char *mod_native_ui_register(const ModNativeUi *r){
    const char *error=NULL;lock();
    if(!supported)error="unsupported";else if(supported<0)error="unavailable";else if(registered.owner[0])error="full";
    else{registered=*r;registered.epoch=epoch;atomic_store(&published,r->features);}
    unlock();return error;
}
unsigned mod_native_ui_features(void){return atomic_load_explicit(&published,memory_order_acquire);}
void mod_native_ui_invalidate(void){lock();if(epoch!=UINT64_MAX)++epoch;if(epoch==UINT64_MAX)supported=-1;atomic_store(&published,0);unlock();}
