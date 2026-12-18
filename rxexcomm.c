/*  Set, drop, or retrieve a variable value from the */
/*  internal variable pool.                          */
#include <cmssys.h>
#include "rexx.h"
#include "stdlib.h"

#define __RXEXCOMM_C__

#ifdef __DEBUG__
#define RXEXCOMM_DBG
#endif

/* The SHVCODE values are defined by CMS in the SVHBLOCK macro.     */
typedef unsigned int SHVCODE;
    #define SHVSTORE 'S'     /* Set variable from given value.      */
    #define SHVFETCH 'F'     /* Copy value of variable to buffer.   */
    #define SHVDROPV 'D'     /* Drop variable.                      */
    #define SHVSYSET 's'     /* Symbolic name Set variable.         */
    #define SHVSYFET 'f'     /* Symbolic name Fetch variable.       */
    #define SHVSYDRO 'd'     /* Symbolic name Drop variable.        */
    #define SHVNEXTV 'N'     /* Fetch "next" variable.              */
    #define SHVPRIV  'P'     /* Fetch private information.          */

/* The SHVRET values are defined by CMS in the SVHBLOCK macro.      */
typedef unsigned int SHVRET;
    #define SHVCLEAN 0x00    /* Execution was OK                    */
    #define SHVBADF  0x80    /* Invalid function code (SHVCODE)     */
    #define SHVBADV  0x10    /* Value too long (EXEC 2 only)        */
    #define SHVBADN  0x08    /* Invalid variable name               */
    #define SHVTRUNC 0x04    /* Truncation occurred during "Fetch"  */
    #define SHVLVAR  0x02    /* Last variable transferred (for "N") */
    #define SHVNEWV  0x01    /* Variable did not exist              */

#ifdef RXEXCOMM_DBG
static BinLeaf *__dbgleaf__;
static Scope __dbgscope__;
static Variable *__dbgvar__;

#define DBGMSG(MSG) { \
    if (context->rexx__debug__) { \
        puts(MSG); \
    } \
}

#define DBGMSGT(TEMPLATE, ...) { \
    if (context->rexx__debug__) { \
        printf(TEMPLATE "\n", __VA_ARGS__); \
    } \
}

#define DBGSCOPE(SCOPE) { \
    __dbgscope__ = (SCOPE); \
    DBGMSGT("RXEXCOMM: parent = %p, items = %d, maxdepth = %d, balancedepth = %d", \
        __dbgscope__->parent, __dbgscope__->items, __dbgscope__->maxdepth, __dbgscope__->balancedepth); \
}

#define DBGLEAF(LEAF) { \
    __dbgleaf__ = (LEAF); \
    __dbgvar__ = __dbgleaf__->value; \
    DBGMSGT("RXEXCOMM: leaf = %p, leaf->key.pstr = %p, leaf->key.len = %d, left=%p, right=%p, stem=%p, exposed=%d" , \
        __dbgleaf__, LSTR(__dbgleaf__->key), LLEN(__dbgleaf__->key), __dbgleaf__->left, __dbgleaf__->right, \
        __dbgvar__->stem, __dbgvar__->exposed); \
    DBGMSGT("RXEXCOMM: leaf->key.str=\"%.*s\"", LLEN(__dbgleaf__->key), LSTR(__dbgleaf__->key)); \
    if (__dbgvar__ != NULL) { \
        if (LTYPE((__dbgvar__->value)) == LSTRING_TY) { \
            DBGMSGT("RXEXCOMM: leaf->value.value.str=\"%.*s\"", \
                LLEN((__dbgvar__->value)) , LSTR((__dbgvar__->value))); \
        } \
    } \
}
#else
#define DBGMSG(MSG) {}
#define DBGMSGT(TEMPLATE, ...) {}
#define DBGSCOPE(SCOPE) {}
#define DBGLEAF(LEAF) {}
#endif /* #ifdef RXEXCOMM_DBG */

static void copy_and_trunc(char *output_buffer, PLstr input, int *output_length, SHVRET *retcode);
static SHVRET get_next(char *varname, int *varname_length, char *buffer_value, int *buffer_length);
static SHVRET gn_get_var(BinLeaf *leaf, Lstr *stem_root, char *varname, int *varname_length,
                         char *buffer_value, int *buffer_length);
static void gn_push_binleaf(BinLeaf *binleaf);
static void gn_push_bintree(BinTree *bintree);
static void gn_push_scope(Scope scope);
static void gn_push_stem(BinLeaf *binleaf);
static void gn_realloc_stack(int min_free);

int __CDECL
RXEXCM(SHVCODE operation, char *varname, int *varname_length,
       char *buffer_value, int *buffer_length) {
/*----------------------------------------------------------*/
/* Entry conditions:                                        */
/*                                                          */
/*   operation                                              */
/*      SHVDROPV: drop variable directly                    */
/*      SHVFETCH: retrieve variable value directly          */
/*      SHVDROPV: drop variable directly                    */
/*      SHVNEXTV: get next REXX variable                    */
/*      SHVPRIV:  get "private data"                        */
/*      SHVSTORE: assign variable directly                  */
/*      SHVSYFET: retrieve variable value symbolically      */
/*      SHVSTORE: assign variable directly                  */
/*      SHVSYDRO: drop variable symbolically                */
/*                                                          */
/*   varname  is a pointer to the name of the REXX variable */
/*            being assigned or retrieved                   */
/*                                                          */
/*   varname_length is a pointer to the length of the       */
/*            variable name.                                */
/*            For operation=0, 1, or 2, the length is the   */
/*            length of the variable name.                  */
/*            For operation=3, it is the size of the buffer */
/*            for returning the variable name.  The length  */
/*            of the retrieved variable name is placed into */
/*            the word pointed to by this pointer.  If the  */
/*            length provided on input is ess than the      */
/*            length of variable name to be retrieved, the  */
/*            portion that will fit is returned to the      */
/*            caller, and the actual name length is passed  */
/*            to the caller in the length word.             */
/*                                                          */
/*   buffer_value  is a pointer to the area containing the  */
/*            data being assigned or to the area to receive */
/*            data being retrieved                          */
/*                                                          */
/*   buffer_length is a pointer to the length of the buffer */
/*            for operation=1, or a pointer to the length   */
/*            of the buffer to receive the data for         */
/*            operation=0 or 3.  The length of the          */
/*            retrieved data is placed into the word        */
/*            pointed to by this pointer. If the length     */
/*            provided on input is less than the length     */
/*            of data to be retrieved, the data that will   */
/*            fit is returned to the caller, and the actual */
/*            data length is passed to the caller in the    */
/*            length word. The caller then allocates a      */
/*            larger buffer and retries the variable        */
/*            retrieval.                                    */
/*----------------------------------------------------------*/
    char *cp;
    char filename[21];
    char response;
    Lstr name;
    Lstr pool;
    Lstr value;
    Lstr tempstr;
    int found;
    RxFile *rxf;
    SHVRET execcomm_result;
    Context *context = (Context *) CMSGetPG();

    /* Build an LSTR to specify that the internal variable  */
    /* pool contains the variable.                          */
    LINITSTR(pool);
    Lfx(&pool, sizeof(dword));
    Licpy(&pool, context->rexx_rx_proc);

    /* Build a 'name' LSTR from the varname argument, if    */
    /* the operation supplues it.                           */
    LINITSTR(name);
    if (operation != SHVNEXTV) {
        Lfx(&name, *varname_length);
        Lmcpy(&name, varname, *varname_length);
    }

    /* Build a 'tempstr' LSTR structure to receive the      */
    /* value of the variable.  We do this because the       */
    /* EXECCOMM documentation says it gets returned as a    */
    /* string, and we may need to convert it.               */
    LINITSTR(tempstr);
    Lfx(&tempstr, 6);
    Lscpy(&tempstr, "VALUE");

    switch (operation) {
        case SHVSTORE:       /* TODO: implement Direct Set. */
        case SHVSYSET:
            /* Assign variable a value from the EXECCOMM    */
            /* caller.                                      */
            RxVarFindName((context->rexx_proc)[context->rexx_rx_proc].scope, &name, &found);
            LINITSTR(value);
            Lfx(&value, *buffer_length);
            MEMCPY(LSTR(value), buffer_value, *buffer_length);
            LLEN(value) = *buffer_length;
            LTYPE(value) = LSTRING_TY;
            response = RxPoolSet(&pool, &name, &value);
            switch (response) {
                case 0:
                    if (found) {
                        execcomm_result = SHVCLEAN;
                    } else {
                    execcomm_result = SHVNEWV;
                    }
                    break;
                case 'P':
                    execcomm_result = SHVBADN;
                    break;
                default:
                    execcomm_result = SHVBADF;
            }
            LFREESTR(value);            /* Release the LSTR */
            break;               /* case SHVSTORE or SHVSET */
        case SHVFETCH:     /* TODO: implement Direct Fetch. */
        case SHVSYFET:
            /* Retrieve a variable value for the EXECCOMM   */
            /* caller.                                      */
            response = RxPoolGet(&pool, &name, &tempstr);
            switch (response) {
                case 0:
                    /* Successfully retrieved.              */
                    execcomm_result = SHVCLEAN;
                    if (LTYPE(tempstr) != LSTRING_TY) {
                        /* Convert number to string. */
                        L2STR(&tempstr);
                    }
                    copy_and_trunc(buffer_value, &tempstr, buffer_length, &execcomm_result);
                    break;
                case 'F':
                    /* No such variable.                    */
                    /* Return the name, with stem-tail      */
                    /* components evaluated, which RxPoolGet*/
                    /*  already filled in as  the value.    */
                    execcomm_result = SHVNEWV;
                    copy_and_trunc(buffer_value, &tempstr, buffer_length, &execcomm_result);
                    break;
                case 'P':
                    execcomm_result = SHVBADN;
                    break;
                default:
                    execcomm_result = SHVBADF;
            }
            break;             /* case SHVFETCH or SHVSYFET */
        case SHVDROPV:      /* TODO: implement Direct Drop. */
        case SHVSYDRO:
            /* Drop variable from the EXECCOMM caller       */
            RxVarFindName((context->rexx_proc)[context->rexx_rx_proc].scope, &name, &found);
            if (found) {
                RxVarDelInd((context->rexx_proc)[context->rexx_rx_proc].scope, &name);
                execcomm_result = SHVCLEAN;
            } else {
                execcomm_result = SHVNEWV;
            }
            break;     /* operation == SHVDROPV or SHVSYDRO */
        case SHVNEXTV:
            /* Get next variable for the EXECCOMM caller.   */
            /* If we've   returned the last variable, free  */
            /* our workarea.                                */
            execcomm_result = get_next(varname, varname_length, buffer_value, buffer_length);
            if (execcomm_result == SHVLVAR) {
                free(context->rxexcomm_gndata);
                context->rxexcomm_gndata = NULL;
            }
            break;                         /* case SHVNEXTV */
        case SHVPRIV:
            /* Retrieve "private data" value for the        */
            /* EXECCOMM caller.                             */
            Lupper(&name);
            LZEROSTR(tempstr);
            execcomm_result = SHVCLEAN;
            switch (LSTR(name)[0]) {
                case 'A':         /* Arg: PARSE ARG string. */
                    if ((context->rexx_proc)[(context->rexx_rx_proc)].arg.a[0]) {
                        Lstrcpy(&tempstr, (context->rexx_proc)[(context->rexx_rx_proc)].arg.a[0]);
                    }
                    break;
                case 'S':    /* Source: PARSE SOURCE string */
                    Lcat(&tempstr, OS);
                    Lcat(&tempstr, " ");

                    switch ((context->rexx_proc)[(context->rexx_rx_proc)].calltype) {
                        case CT_PROCEDURE:
                            Lcat(&tempstr, "SUBROUTINE");
                            break;
                        case CT_FUNCTION:
                            Lcat(&tempstr, "FUNCTION");
                            break;
                        default:
                            Lcat(&tempstr, "COMMAND");
                    }
                    Lcat(&tempstr, " ");
                    rxf = (context->compileCompileClause)[0].fptr;
                    memset(filename, ' ', sizeof(filename));
                    /* Convert to ASCIIZ */
                    L2STR(&(rxf->name));
                    LASCIIZ(rxf->name);
                    /* "fn.ft.fm" -> "fn ft fm" */
                    strcpy(filename, LSTR(rxf->name));
                    if ((cp = strchr(filename, '.')) != NULL) *cp = ' ';
                    if ((cp = strchr(cp+1, '.')) != NULL) *cp = ' ';
                    Lcat(&tempstr, filename);
                    Lcat(&tempstr, " ");
                    Lcat(&tempstr, (context->rexx_prgname));
                    Lcat(&tempstr, " ");
#define IS_PSW(field) (LLEN(*(field)) == 8 && LSTR(*(field))[3] == 0x00)
                    if (IS_PSW((context->rexx_proc)[(context->rexx_rx_proc)].env->name))
                        Lcat(&tempstr, "?");
                    else
                        Lstrcat(&tempstr, (context->rexx_proc)[(context->rexx_rx_proc)].env->name);
#undef IS_PSW
                    break;
                case 'V': /* Version: PARSE VERSION string. */
                    Lcat(&tempstr, context->interpre_versionstr);
                    break;
                default:
                   execcomm_result = SHVBADV;
            }
            if (execcomm_result == SHVCLEAN) {
                copy_and_trunc(buffer_value, &tempstr, buffer_length, &execcomm_result);
            }
            break;                          /* case SHVPRIV */
        default:
            execcomm_result = SHVBADF;
    } /* switch (operation) */

    LFREESTR(tempstr);                  /* Release the LSTR */
    LFREESTR(pool);                     /* Release the LSTR */
    LFREESTR(name);                     /* Release the LSTR */

    return execcomm_result;
}

/* Copy as much of the input LSTR value to the output buffer */
/* as will fit, set the truncation flag if the buffer isn't  */
/* big enough, and set the output length to the input length,*/
/* even if it was truncated.                                 */
static void
copy_and_trunc(char *output_buffer, PLstr input, int *output_length, SHVRET *retcode) {

    if (*output_length >= LLEN(*input)) {
        MEMCPY(output_buffer, LSTR(*input), LLEN(*input));
    } else {
        MEMCPY(output_buffer, LSTR(*input), *output_length);
        *retcode |= SHVTRUNC;
    }
    *output_length = LLEN(*input);
}

/* Get the next available variable.
 *
 * This routine walks the variable pool, similar to variable.c:RxReadVarTree(),
 * but it gets called over and over, returning one variable on each call.  The
 * state necessary to do that is carried in the RxExCommGnData struct, pointed
 * to by context->rxexcomm_gndata.  The variables are returned in an undefined
 * order, as per IBM's EXECCOMM documentation.
 *
 * Note that certain actions outside this module can disturb the variable pool
 * and that those actions will free() our RxExCommGnData struct, causing us to
 * start over from the beginning.  That is intentional, and is the expected
 * behavior as per IBM's EXECCOMM documentation.  Note also that the struct is
 * managed by malloc()/realloc()/free, not MALLOC()/REALLOC()/FREE(), because
 * some of those actions happen in ASSEMBLE files where the macros aren't
 * available.
 */
static SHVRET get_next(char *varname, int *varname_length, char *buffer_value, int *buffer_length) {
    int i;
    RxExCommStackItem *next_item, *this_item;
    Context *context = (Context *) CMSGetPG();

    if (!context->rxexcomm_gndata) {
        /* This is the first fetch-next request in a        */
        /* sequence, so set everything up.                  */
        DBGMSG("RXEXCOMM: Obtaining GN_DATA");
        gn_realloc_stack(0);  /* Allocate the stack struct. */
        context->rxexcomm_gndata->stem_root = NULL;
        context->rxexcomm_gndata->index = -1;
        gn_push_scope(context->rexx_proc[context->rexx_rx_proc].scope);
        DBGSCOPE(context->rexx_proc[context->rexx_rx_proc].scope);
    }
    /* Loop until we find a variable we can return, or      */
    /* until we're done.                                    */
    while (context->rxexcomm_gndata->index >= 0) {
        DBGMSGT("RXEXCOMM: At loop-top, index=%d", context->rxexcomm_gndata->index);
        this_item = &(context->rxexcomm_gndata->stack[context->rxexcomm_gndata->index]);
        next_item = this_item + 1;
        if (this_item->todo == 0) {
            switch (this_item->type) {
                case RXEXCOMM_STACK_TYPE_SCOPE:
                    DBGMSG("RXEXCOMM: Popping scope");
                    break;
                case RXEXCOMM_STACK_TYPE_BINTREE:
                    DBGMSG("RXEXCOMM: Popping bintree");
                    break;
                case RXEXCOMM_STACK_TYPE_STEMROOT:
                    DBGMSG("RXEXCOMM: Popping stem");
                    break;
                case RXEXCOMM_STACK_TYPE_BINLEAF:
                    DBGMSG("RXEXCOMM: Popping binleaf");
                    break;
                default:
                    DBGMSGT("RXEXCOMM: Popping unknown type %d", this_item->type);
            }
            this_item->type = RXEXCOMM_STACK_TYPE_UNUSED;
            this_item->item.bintree = 0;
            this_item->flags = 0;
            context->rxexcomm_gndata->index--;
            continue;
        }
        switch (this_item->type) {
            case RXEXCOMM_STACK_TYPE_SCOPE:
                /* We're at the top of a scope, add its     */
                /* non-empty trees and enter the first one. */
                DBGMSGT("RXEXCOMM: Pushing bintrees for scope %p", this_item->item.scope);
                this_item->todo = 0;
                for (i = VARTREES - 1; i >= 0; i--) {
                    if (
                            (&(this_item->item.scope[i]) != NULL) &&
                            (this_item->item.scope[i].parent != NULL) &&
                            (this_item->item.scope[i].items != 0)
                        ) {
                          gn_push_bintree(&(this_item->item.scope[i]));
                    }
                }
                continue;
            case RXEXCOMM_STACK_TYPE_BINTREE:
                /* We're at the top of a bintree and it     */
                /* isn't fully processed, enter it.         */
                DBGMSGT("RXEXCOMM: Entering bintree %p", this_item->item.bintree);
                this_item->todo = 0;
                gn_realloc_stack(this_item->item.bintree->maxdepth);
                gn_push_binleaf(this_item->item.bintree->parent);
                continue;
            case RXEXCOMM_STACK_TYPE_STEMROOT:
                if (!(this_item->flags & RXEXCOMM_STACK_STEM_ACTIVE)) {
                    /* We're at the root binleaf of an      */
                    /* unprocessed stem.  Enter its scope.  */
                    DBGMSGT("RXEXCOMM: Entering scope for stem and setting stem_root=%.*s",
                        LLEN(this_item->item.binleaf->key), LSTR(this_item->item.binleaf->key));
                    this_item->flags |= RXEXCOMM_STACK_STEM_ACTIVE;
                    context->rxexcomm_gndata->stem_root = &(this_item->item.binleaf->key);
                    DBGSCOPE(((Variable *) (this_item->item.binleaf->value))->stem);
                    gn_push_scope(((Variable *) (this_item->item.binleaf->value))->stem);
                } else {
                    /* We're at the root binleaf of a       */
                    /* processed stem.  Clear the stem name */
                    /* pointer.                             */
                    DBGMSG("RXEXCOMM: Forgetting stem_root");
                    context->rxexcomm_gndata->stem_root = NULL;
                    this_item->flags |= RXEXCOMM_STACK_STEM_DONE;
                    this_item->todo = 0;
                }
                continue;
            case RXEXCOMM_STACK_TYPE_BINLEAF:
                if (this_item->todo & RXEXCOMM_STACK_TODO_LEFT) {
                    /* There's an unprocessed left binleaf, */
                    /* enter it.                            */
                    DBGMSG("RXEXCOMM: Entering left binleaf");
                    DBGLEAF(this_item->item.binleaf);
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_LEFT);
                    gn_push_binleaf(this_item->item.binleaf->left);
                    continue;
                }
                if (this_item->todo & RXEXCOMM_STACK_TODO_RIGHT) {
                    /* There's an unprocessed right binleaf, */
                    /* enter it.                            */
                    DBGMSG("RXEXCOMM: Entering right binleaf of:");
                    DBGLEAF(this_item->item.binleaf);
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_RIGHT);
                    gn_push_binleaf(this_item->item.binleaf->right);
                    continue;
                }
                if (this_item->todo & RXEXCOMM_STACK_TODO_STEM) {
                    /* There's an unprocessed stem scope,   */
                    /* add it.                              */
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_STEM);
                    gn_push_stem(this_item->item.binleaf);
                    continue;
                }
                if (this_item->todo & RXEXCOMM_STACK_TODO_VAR) {
                    /* This binleaf is unprocessed, return  */
                    /* it to the caller.                    */
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_VAR);
                    DBGMSG("RXEXCOMM: Returning variable value");
                    return gn_get_var(this_item->item.binleaf, context->rxexcomm_gndata->stem_root,
                        varname, varname_length, buffer_value, buffer_length);
                    /* notreached */
                }
                break;
            default:
                /* This should be impossible.               */
                printf("Unknown RxExCommStackItem type value %d in item %d\n", this_item->type,
                    context->rxexcomm_gndata->index);
                return SHVBADF; /* Invalid operation */
        }
    }
    /* We scanned the whole variable set and found nothing  */
    /* more.  We're done.                                   */
    DBGMSG("RXEXCOMM: No more variables");
    free(context->rxexcomm_gndata);
    context->rxexcomm_gndata = NULL;
    return SHVLVAR;
}

/* Retrieve a variable name and value for the EXECCOMM      */
/* caller.                                                  */
static SHVRET gn_get_var(BinLeaf *leaf, Lstr *stem_root, char *varname,
                      int *varname_length, char *buffer_value, int *buffer_length) {
    int len;
    SHVRET rc = SHVCLEAN;
    Lstr tempstr;
    Variable *var;
    int stem_root_len = 0;
    RxExCommStackItem *next_item;
    Context *context = (Context *) CMSGetPG();

    LINITSTR(tempstr);
    next_item = &(context->rxexcomm_gndata->stack[context->rxexcomm_gndata->index]) + 1;
    DBGMSGT("RXEXCOMM: In gn_get_var(%p, %p, %p, %d, %p, %d)", leaf, stem_root,
        varname, *varname_length, buffer_value, *buffer_length);
    DBGLEAF(leaf);
    DBGMSGT("RXEXCOMM: LLEN(leaf->key) = %d", LLEN(leaf->key));
    DBGMSGT("RXEXCOMM: Stem root @%p", stem_root);
    varname[0] = '\0';
    if (stem_root) {
        stem_root_len = LLEN(*stem_root);
        if (stem_root_len > (*varname_length - 1)) {
            stem_root_len = *varname_length - 1;
            rc |= SHVTRUNC; /* Tell caller name truncated */
        }
        DBGMSGT("RXEXCOMM: stem_root_len = %d", stem_root_len);
        MEMCPY(varname, LSTR(*stem_root), stem_root_len);
        varname[stem_root_len] = '\0';
    }
    len = LLEN(leaf->key);
    if ((len + stem_root_len) > (*varname_length - 1)) {
        len = (*varname_length - 1) - stem_root_len;
        rc |= SHVTRUNC;       /* Tell caller name truncated */
    }
    DBGMSGT("RXEXCOMM: len = %d", len);
    /* Copy as much as fits.                                */
    MEMCPY(varname + stem_root_len, LSTR(leaf->key), len);
    /* Tell caller how big it should be.                    */
    *varname_length = stem_root_len + LLEN(leaf->key);
    varname[stem_root_len + len] = '\0';
    DBGMSGT("RXEXCOMM: varname_length = %d", *varname_length);
    DBGMSGT("RXEXCOMM: name=\"%.*s\"", *varname_length, varname);

    var = (Variable *) (leaf->value);
    Lstrcpy(&tempstr, &(var->value));
    L2STR(&tempstr); /* Get value as a string for EXECCOMM. */
    if (LLEN(tempstr) > *buffer_length) {
        rc |= SHVTRUNC;      /* Tell caller value truncated */
    }
    len = (LLEN(tempstr) < *buffer_length) ? LLEN(tempstr) : *buffer_length;
    /* Copy as much as fits.                                */
    MEMCPY(buffer_value, LSTR(tempstr), len);
    *buffer_length = LLEN(tempstr);
    DBGMSGT("RXEXCOMM: value=\"%.*s\"", *buffer_length, buffer_value);
    LFREESTR(tempstr);

    DBGMSGT("RXEXCOMM: rc = %d", rc);
    return rc;
}

/* Push the supplied BinLeaf onto the stack and mark it for */
/* processing.                                              */
static void gn_push_binleaf(BinLeaf *binleaf) {
    Context *context = (Context *) CMSGetPG();
    RxExCommStackItem *next_item;
    Lstr *varname;

    DBGMSG("RXEXCOMM: Pushing binleaf");
    gn_realloc_stack(0);
    next_item = &(context->rxexcomm_gndata->stack[context->rxexcomm_gndata->index]) + 1;
    memset(next_item, 0, sizeof(RxExCommStackItem));
    next_item->type = RXEXCOMM_STACK_TYPE_BINLEAF;
    next_item->item.binleaf = binleaf;
    if (binleaf->left) {
        DBGMSG("RXEXCOMM: Setting TODO_LEFT");
        next_item->todo |= RXEXCOMM_STACK_TODO_LEFT;
    }
    if (binleaf->right) {
        DBGMSG("RXEXCOMM: Setting TODO_RIGHT");
        next_item->todo |= RXEXCOMM_STACK_TODO_RIGHT;
    }
    varname = &(binleaf->key);
    DBGMSGT("RXEXCOMM: len = %d, varname=\"%.*s\"", LLEN(*varname), LLEN(*varname), LSTR(*varname));
    if (LSTR(*varname)[LLEN(*varname) - 1] != '.') {
        /* We don't output the default value of the stem    */
        /* tail, because VM/SP doesn't.                     */
        DBGMSG("RXEXCOMM: Setting TODO_VAR");
        next_item->todo |= RXEXCOMM_STACK_TODO_VAR;
    }
    if (((Variable *) (binleaf->value))->stem) {
        DBGMSG("RXEXCOMM: Setting TODO_STEM");
        next_item->todo |= RXEXCOMM_STACK_TODO_STEM;
    }
    context->rxexcomm_gndata->index++;
    DBGLEAF(binleaf);
}

/* Push the supplied BinTree onto the stack and mark it for */
/* processing.                                              */
static void gn_push_bintree(BinTree *bintree) {
    Context *context = (Context *) CMSGetPG();
    RxExCommStackItem *next_item;

    gn_realloc_stack(0);
    next_item = &(context->rxexcomm_gndata->stack[context->rxexcomm_gndata->index]) + 1;
    memset(next_item, 0, sizeof(RxExCommStackItem));
    next_item->type = RXEXCOMM_STACK_TYPE_BINTREE;
    next_item->item.bintree = bintree;
    next_item->todo |= RXEXCOMM_STACK_TODO_MISC;
    context->rxexcomm_gndata->index++;
}

/* Push the supplied Scope onto the stack and mark it for   */
/* processing.                                              */
static void gn_push_scope(Scope scope) {
    Context *context = (Context *) CMSGetPG();
    RxExCommStackItem *next_item;

    gn_realloc_stack(0);
    next_item = &(context->rxexcomm_gndata->stack[context->rxexcomm_gndata->index]) + 1;
    memset(next_item, 0, sizeof(RxExCommStackItem));
    next_item->type = RXEXCOMM_STACK_TYPE_SCOPE;
    next_item->item.scope = scope;
    next_item->todo |= RXEXCOMM_STACK_TODO_MISC;
    context->rxexcomm_gndata->index++;
}

/* Push the supplied stem BinLeaf onto the stack and mark   */
/* it for processing.                                       */
static void gn_push_stem(BinLeaf *binleaf) {
    Context *context = (Context *) CMSGetPG();
    RxExCommStackItem *next_item;

    gn_realloc_stack(0);
    next_item = &(context->rxexcomm_gndata->stack[context->rxexcomm_gndata->index]) + 1;
    memset(next_item, 0, sizeof(RxExCommStackItem));
    next_item->type = RXEXCOMM_STACK_TYPE_STEMROOT;
    next_item->item.binleaf = binleaf;
    next_item->todo |= RXEXCOMM_STACK_TODO_MISC;
    next_item->todo |= RXEXCOMM_STACK_TODO_MISC;
    context->rxexcomm_gndata->index++;
    DBGLEAF(binleaf);
}

/* Reallocate the RxExCommGnData struct to ensure some free */
/* entries.  /* If min_free is 0, use RXEXCOMM_STACK_CHUNK  */
/* instead.                                                 */
static void gn_realloc_stack(int min_free) {
    int items;
    size_t size;
    Context *context = (Context *) CMSGetPG();

    if (min_free == 0) {
        min_free = RXEXCOMM_STACK_CHUNK;
    }
    if (!(context->rxexcomm_gndata) || !(context->rxexcomm_gndata->stack_len)) {
        items = min_free;  /* Allocate a new stack struct. */
    } else {
        if ((context->rxexcomm_gndata->stack_len - context->rxexcomm_gndata->index) >= min_free) {
            return; /* There are enough free items. */
        }
        items = context->rxexcomm_gndata->index + min_free;
    }
    size = (sizeof(RxExCommGnData)) + (sizeof((((RxExCommGnData *) 0)->stack[0]))* items);
    /* not REALLOC() - see hostcmd.assemble:EXECCOMM */
    context->rxexcomm_gndata = realloc(context->rxexcomm_gndata, size);
    context->rxexcomm_gndata->stack_len = items;
}
