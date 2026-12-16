/*  Set, drop, or retrieve a variable value from the */
/*  internal variable pool.                          */
#include <cmssys.h>
#include "rexx.h"
#include "stdlib.h"

#define __RXEXCOMM_C__

#ifdef __DEBUG__
#define RXEXCOMM_DBG
#endif

#define RXEXCOMM_DBG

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

static int get_next(char *varname, int *varname_length, char *buffer_value, int *buffer_length);
static int gn_get_var(BinLeaf *leaf, Lstr *stem_root, char *varname, int *varname_length,
                      char *buffer_value, int *buffer_length);
static void gn_push_binleaf(BinLeaf *binleaf);
static void gn_push_bintree(BinTree *bintree);
static void gn_push_scope(Scope scope);
static void gn_push_stem(BinLeaf *binleaf);
static void gn_realloc_stack(int min_free);

int __CDECL
RXEXCM(int operation, char *varname, int *varname_length,
       char *buffer_value, int *buffer_length) {
/*----------------------------------------------------------*/
/* Entry conditions:                                        */
/*                                                          */
/*   operation set to 0 to retrieve a REXX variable value   */
/*            set to 1 to assign a REXX variable value      */
/*            set to 2 to drop a REXX variable value        */
/*            set to 3 to get the next REXX variable value  */
/*            set to 4 to get the REXX "private data"       */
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
    char *versionstr;
    Lstr name;
    Lstr pool;
    Lstr value;
    Lstr tempstr;
    int rc = 0;
    int actual_length;
    int vslen;
    RxFile *rxf;
    Context *context = (Context *) CMSGetPG();

    /* Build an LSTR to specify that the internal     */
    /* variable pool contains the variable.           */

    LINITSTR(pool);
    Lfx(&pool, sizeof(dword));
    Licpy(&pool, context->rexx_rx_proc);

    /* Build a 'name' LSTR from the varname argument, */
    /* if the operation supplues it.                  */

    LINITSTR(name);
    if (operation != 3) {
        Lfx(&name, *varname_length);
        Lmcpy(&name, varname, *varname_length);
    }

    /* Build a 'tempstr' LSTR structure to receive    */
    /* the value of the variable.  We do this because */
    /* the EXECCOMM documentation says it gets        */
    /* returned as a string, and we may need to       */
    /* convert it.                                    */

    LINITSTR(tempstr);
    Lfx(&tempstr, 6);
    Lscpy(&tempstr, "VALUE");

    if (operation == 1) {
        /* Assign variable a value from the EXECCOMM caller    */

        /* Build a'value' LSTR from the buffer_value           */
        /* and buffer_length input parameters.                 */

        LINITSTR(value);
        Lfx(&value, *buffer_length);
        /* Lscpy(&value, buffer_value);                        */
        /* We move in the value ourselves instead of calling   */
        /* Lscpy, to support data buffers which contain        */
        /* binary zeros. Lscpy has problems with that.         */
        MEMCPY(LSTR(value), buffer_value, *buffer_length);
        LLEN(value) = *buffer_length;
        LTYPE(value) = LSTRING_TY;

        /* Set the variable value                              */

        response = RxPoolSet(&pool, &name, &value);
        LFREESTR(value);                   /* Release the LSTR */
    } else if (operation == 0) {
        /* Retrieve a variable value for the EXECCOMM caller   */

        response = RxPoolGet(&pool, &name, &tempstr);

        if (response == 0) {
            /* If variable has a numeric value, convert it to    */
            /* the character form required by the EXECCOMM       */
            /* specification.                                    */

            if (LTYPE(tempstr) != LSTRING_TY) {
                L2STR(&tempstr); /* Convert numeric to string      */
            }

            /* If the data is longer than the size of the caller */
            /* provided data area, truncate the data we return to*/
            /* fit in the area, and inform the caller by setting */
            /* Return Code 4. Return the actual length in the    */
            /* caller word pointed to by buffer_length.          */

            actual_length = LLEN(tempstr); /* Actual data length */

            /* Copy all of the data if it will fit.              */
            if (*buffer_length >= actual_length) {
                MEMCPY(buffer_value, LSTR(tempstr), actual_length);
            } else {
                /* Copy the part of the data that will fit.        */
                MEMCPY(buffer_value, LSTR(tempstr), *buffer_length);
                rc = 4; /* Tell caller value truncated */
            }

            /* Return the actual data length to the caller.       */
            *buffer_length = actual_length;
        }
    } else if (operation == 2) {
        /* Drop variable from the EXECCOMM caller                 */
        RxVarDelInd((context->rexx_proc)[context->rexx_rx_proc].scope, &name);
    } else if (operation == 3) {
        /* Get next variable for the EXECCOMM caller.  If we've   */
        /* returned the last variable, free our workarea.         */
        rc = get_next(varname, varname_length, buffer_value, buffer_length);
        if (rc == 6) {
           free(context->rxexcomm_gndata);
           context->rxexcomm_gndata = NULL;
        }
    } else if (operation == 4) {
        /* Retrieve "private data" value for the EXECCOMM caller */
        Lupper(&name);
        LZEROSTR(tempstr);
        switch (LSTR(name)[0]) {
            case 'A': /* Arg - the PARSE ARG string. */
                if ((context->rexx_proc)[(context->rexx_rx_proc)].arg.a[0]) {
                    Lstrcpy(&tempstr, (context->rexx_proc)[(context->rexx_rx_proc)].arg.a[0]);
                }
                response = 0;
                break;
            case 'S': /* Source - the PARSE SOURCE string: "os calltype fn ft fm pgmname env". */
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
                response = 0;
                break;
            case 'V': /* Version - the PARSE VERSION string. */
                /* We know that rexx.h:VERSIONSTR ends with "Mmm dd yyyy", and we
                   need it to be "dd Mmm yyyy". You can't do that in a #define,
                   so we do it here instead :-(
                 */
                vslen = strlen(VERSIONSTR);
                versionstr = MALLOC(vslen+1, "versionString");
                strcpy(versionstr, VERSIONSTR);
                strncpy(versionstr + vslen-8,  VERSIONSTR + vslen-11, 3); // "Mmm"
                strncpy(versionstr + vslen-11, VERSIONSTR + vslen-7,  3); // "dd "
                Lcat(&tempstr, versionstr);
                FREE(versionstr);
                response = 0;
                break;
            default:
               response = 'F'; /* Bad variable name */
        }

        if (response == 0) {
            /* If the data is longer than the size of the caller */
            /* provided data area, truncate the data we return to*/
            /* fit in the area, and inform the caller by setting */
            /* Return Code 4. Return the actual length in the    */
            /* caller word pointed to by buffer_length.          */

            actual_length = LLEN(tempstr); /* Actual data length */

            /* Copy all of the data if it will fit.              */
            if (*buffer_length >= actual_length) {
                MEMCPY(buffer_value, LSTR(tempstr), actual_length);
            } else {
                /* Copy the part of the data that will fit.        */
                MEMCPY(buffer_value, LSTR(tempstr), *buffer_length);
                rc = 4; /* Tell caller value truncated */
            }

            /* Return the actual data length to the caller.       */
            *buffer_length = actual_length;
        }
    } else
        rc = 5;       /* Invalid operation */

    LFREESTR(tempstr);                   /* Release the LSTR */
    LFREESTR(pool);                      /* Release the LSTR */
    LFREESTR(name);                      /* Release the LSTR */

    if (response == 'P') {
        rc = 3;             /* Problem with the pool variable */
    }

    if (response == 'F') {
        rc = 2;       /* Variable name malformed or not found */
    }
    return rc;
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
static int get_next(char *varname, int *varname_length, char *buffer_value, int *buffer_length) {
    int i;
    RxExCommStackItem *next_item, *this_item;
    Context *context = (Context *) CMSGetPG();

    /* If this is the first fetch-next request in a sequence, set everything up. */
    if (!context->rxexcomm_gndata) {
        DBGMSG("RXEXCOMM: Obtaining GN_DATA");
        gn_realloc_stack(0);    /* Allocate the stack struct. */
        context->rxexcomm_gndata->stem_root = NULL;
        context->rxexcomm_gndata->index = -1;        /* gn_push_scope() will increment it. */
        gn_push_scope(context->rexx_proc[context->rexx_rx_proc].scope);
        DBGSCOPE(context->rexx_proc[context->rexx_rx_proc].scope);
    }
    /* Loop until we find a variable we can return, or until we're done. */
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
                /* We're at the top of a scope, add its non-empty trees and enter the first one. */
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
                /* We're at the top of a bintree and it isn't fully processed, enter it. */
                DBGMSGT("RXEXCOMM: Entering bintree %p", this_item->item.bintree);
                this_item->todo = 0;
                gn_realloc_stack(this_item->item.bintree->maxdepth);
                gn_push_binleaf(this_item->item.bintree->parent);
                continue;
            case RXEXCOMM_STACK_TYPE_STEMROOT:
                if (!(this_item->flags & RXEXCOMM_STACK_STEM_ACTIVE)) {
                    /* We're at the root binleaf of an unprocessed stem.  Enter its scope. */
                    DBGMSGT("RXEXCOMM: Entering scope for stem and setting stem_root=%.*s",
                        LLEN(this_item->item.binleaf->key), LSTR(this_item->item.binleaf->key));
                    this_item->flags |= RXEXCOMM_STACK_STEM_ACTIVE;
                    context->rxexcomm_gndata->stem_root = &(this_item->item.binleaf->key);
                    DBGSCOPE(((Variable *) (this_item->item.binleaf->value))->stem);
                    gn_push_scope(((Variable *) (this_item->item.binleaf->value))->stem);
                } else {
                    /* We're at the root binleaf of a processed stem.  Clear the stem name pointer. */
                    DBGMSG("RXEXCOMM: Forgetting stem_root");
                    context->rxexcomm_gndata->stem_root = NULL;
                    this_item->flags |= RXEXCOMM_STACK_STEM_DONE;
                    this_item->todo = 0;
                }
                continue;
            case RXEXCOMM_STACK_TYPE_BINLEAF:
                if (this_item->todo & RXEXCOMM_STACK_TODO_LEFT) {
                    /* There's an unprocessed left binleaf, enter it. */
                    DBGMSG("RXEXCOMM: Entering left binleaf");
                    DBGLEAF(this_item->item.binleaf);
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_LEFT);
                    gn_push_binleaf(this_item->item.binleaf->left);
                    continue;
                }
                if (this_item->todo & RXEXCOMM_STACK_TODO_RIGHT) {
                    /* There's an unprocessed right binleaf, enter it. */
                    DBGMSG("RXEXCOMM: Entering right binleaf of:");
                    DBGLEAF(this_item->item.binleaf);
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_RIGHT);
                    gn_push_binleaf(this_item->item.binleaf->right);
                    continue;
                }
                if (this_item->todo & RXEXCOMM_STACK_TODO_STEM) {
                    /* There's an unprocessed stem scope, add it. */
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_STEM);
                    gn_push_stem(this_item->item.binleaf);
                    continue;
                }
                if (this_item->todo & RXEXCOMM_STACK_TODO_VAR) {
                    /* This binleaf is unprocessed, return it to the caller. */
                    this_item->todo &= (0xFF-RXEXCOMM_STACK_TODO_VAR);
                    DBGMSG("RXEXCOMM: Returning variable value");
                    return gn_get_var(this_item->item.binleaf, context->rxexcomm_gndata->stem_root,
                        varname, varname_length, buffer_value, buffer_length);
                    /* notreached */
                }
                break;
            default:
                /* This should be impossible. */
                printf("Unknown RxExCommStackItem type value %d in item %d\n", this_item->type,
                    context->rxexcomm_gndata->index);
                return 5; /* Invalid operation */
        }
    }
    /* We scanned the whole variable set and found nothing more.  We're done. */
    DBGMSG("RXEXCOMM: No more variables");
    free(context->rxexcomm_gndata);
    context->rxexcomm_gndata = NULL;
    return 6;  /* No more variables left. */
}

/* Retrieve a variable name and value for the EXECCOMM caller.   */
/* Returns 4 if either name or value are truncated, 0 otherwise. */
static int gn_get_var(BinLeaf *leaf, Lstr *stem_root, char *varname,
                      int *varname_length, char *buffer_value, int *buffer_length) {
    int len;
    int rc = 0;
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
            rc = 4; /* Tell caller name truncated */
        }
        DBGMSGT("RXEXCOMM: stem_root_len = %d", stem_root_len);
        MEMCPY(varname, LSTR(*stem_root), stem_root_len);
        varname[stem_root_len] = '\0';
    }
    len = LLEN(leaf->key);
    if ((len + stem_root_len) > (*varname_length - 1)) {
        len = (*varname_length - 1) - stem_root_len;
        rc = 4; /* Tell caller name truncated */
    }
    DBGMSGT("RXEXCOMM: len = %d", len);
    MEMCPY(varname + stem_root_len, LSTR(leaf->key), len);  /* Copy as much as fits. */
    *varname_length = stem_root_len + LLEN(leaf->key);  /* Tell caller how big it should be. */
    varname[stem_root_len + len] = '\0';
    DBGMSGT("RXEXCOMM: varname_length = %d", *varname_length);
    DBGMSGT("RXEXCOMM: name=\"%.*s\"", *varname_length, varname);

    var = (Variable *) (leaf->value);
    Lstrcpy(&tempstr, &(var->value));
    L2STR(&tempstr);  /* Get value as a string for EXECCOMM. */
    if (LLEN(tempstr) > *buffer_length) {
        rc = 4; /* Tell caller value truncated */
    }
    len = (LLEN(tempstr) < *buffer_length) ? LLEN(tempstr) : *buffer_length;
    MEMCPY(buffer_value, LSTR(tempstr), len);  /* Copy as much as fits. */
    *buffer_length = LLEN(tempstr);
    DBGMSGT("RXEXCOMM: value=\"%.*s\"", *buffer_length, buffer_value);
    LFREESTR(tempstr);

    DBGMSGT("RXEXCOMM: rc = %d", rc);
    return rc;
}

/* Push the supplied BinLeaf onto the stack and mark it for processing. */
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
        /* We don't output the default value of the stem tail, because VM/SP doesn't. */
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

/* Push the supplied BinTree onto the stack and mark it for processing. */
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

/* Push the supplied Scope onto the stack and mark it for processing. */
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

/* Push the supplied stem BinLeaf onto the stack and mark it for processing. */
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

/* Reallocate the RxExCommGnData struct to ensure some free entries. */
/* If min_free is 0, use RXEXCOMM_STACK_CHUNK instead. */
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
