/* Global Variable Context - for reentrancy */
#define __CONTEXT_C__

#include <stdio.h>
#include <stdlib.h>
#include <cmssys.h>
#include "context.h"

void InitContext() {
    Context *context = (Context *) CMSPGAll(sizeof(Context));
    int n;

    /* bmem.c */
    context->bmem_mem_head = NULL;
    context->bmem_total_mem = 0L;

    /* lstring.h */
    context->lstring_lLastScannedNumber = 0.0;
#ifdef __CMS__
    context->lstring_lNumericDigits = 9;
#else
    context->lstring_lNumericDigits = LMAXNUMERICDIGITS;
#endif

    /* ltime.c */
    context->ltime_elapsed = 0.0;

    /* rexx.h */
    (context->rexx__debug__) = 0;

    /* rexxfunc.c */
    context->rexxfunc_ExtraFuncs = NULL;

    /* interpre.c */
    context->interpre_no_user_fp = 0;
    context->interpre_no_loc_fp = 0;
    context->interpre_no_sys_fp = 0;
    context->interpre_options = 0UL;
    context->interpre_SignalCondition[0] = '\0';
    context->interpre_SignalDescription[0] = '\0';
    context->interpre_SignalLine[0] = '\0';
    /* We know that rexx.h:VERSIONSTR ends with "Mmm dd yyyy", and we
       need it to be "dd Mmm yyyy". You can't do that in a #define,
       so we do it here instead :-(
     */
    n = strlen(VERSIONSTR);
    context->interpre_versionstr = MALLOC(n + 1, "versionString");
    strcpy(context->interpre_versionstr, VERSIONSTR);
    strncpy(context->interpre_versionstr + n - 8,  VERSIONSTR + n - 11, 3); // "Mmm"
    strncpy(context->interpre_versionstr + n - 11, VERSIONSTR + n - 7,  3); // "dd "

    context->rawstdin = fopen("CONSOLE", "rb");

    /* rxexcomm.c */
    context->rxexcomm_gndata = NULL;
}

#undef __CONTEXT_C__
