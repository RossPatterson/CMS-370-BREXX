#ifndef __RXEXCOMM_H__
#define __RXEXCOMM_H__

typedef
struct t_rxexcomm_stack_item {
    union {
        Scope scope;                   /* Scope collection of variable trees*/
        BinTree *bintree;               /* Variable tree within a scope.    */
        BinLeaf *binleaf;               /* Variable tree branch or leaf.    */
    } item;
    unsigned char todo;                 /* Actions left to be performed:    */
#define RXEXCOMM_STACK_TODO_VAR   0x80  /* - Variable must be processed.    */
#define RXEXCOMM_STACK_TODO_LEFT  0x40  /* - Left node must be processed.   */
#define RXEXCOMM_STACK_TODO_MISC  0x20  /* - Some other type of processing. */
#define RXEXCOMM_STACK_TODO_RIGHT 0x10  /* - Right node must be processed.  */
#define RXEXCOMM_STACK_TODO_STEM  0x08  /* - Stem scope must be processed.  */
    unsigned char type;                 /* Type of this item:               */
#define RXEXCOMM_STACK_TYPE_UNSET    0  /*  - Not set.                      */
#define RXEXCOMM_STACK_TYPE_UNUSED   1  /*  - Unused.                       */
#define RXEXCOMM_STACK_TYPE_SCOPE    2  /*  - Set of trees (root or stem).  */
#define RXEXCOMM_STACK_TYPE_BINTREE  3  /*  - Root of a tree.               */
#define RXEXCOMM_STACK_TYPE_BINLEAF  4  /*  - Branch or leaf of tree.       */
#define RXEXCOMM_STACK_TYPE_STEMROOT 5  /*  - Root of a stem scope.         */
    unsigned char flags;                /* Flags:                           */
#define RXEXCOMM_STACK_STEM_DONE    0x80 /*  - Node is a processed stem root*/
#define RXEXCOMM_STACK_STEM_ACTIVE  0x40 /*  - Node is an active stem root. */
    unsigned char unused;
} RxExCommStackItem;

typedef
struct t_rxexcomm_gn_data {
    int stack_len;                      /* Size of stack in items.          */
    int index;                          /* Current index into stack.        */
    Lstr *stem_root;                    /* "STEM." of "STEM.tail".          */
    unsigned int unused;
    RxExCommStackItem stack[1];         /* First item of stack array.       */
} RxExCommGnData;

/* Expand the stack by this many at at time. */
#define RXEXCOMM_STACK_CHUNK 10
#endif
