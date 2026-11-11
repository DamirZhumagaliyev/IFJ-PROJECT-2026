#include "generator.h"
#include "utils.h"

static bool gen_expr(Context *ctx, const Node *expr, FILE *out)
{
    if (expr->kind == N_INTEGER) {
        return fprintf(out, "PUSHS int@%s\n", expr->token.text) >= 0;
    }
    if (expr->kind == N_UNARY && expr->token.kind == T_MINUS) {
        if (fputs("PUSHS int@0\n", out) == EOF) return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs("SUBS\n", out) == EOF)        return false;
        return true;
    }
    if (expr->kind == N_STRING)
    {
        if (fputs("PUSHS string@", out) == EOF) return false;

        for (size_t i = 0; i < expr->token.length; i++) 
        {
            unsigned char c = expr->token.text[i];

            if (c <= 32 || c == '#' || c == '\\' || c >= 127) 
                {if (fprintf(out, "\\%03u", (unsigned)c) < 0) return false;}
            else
                {if (fputc(c, out) == EOF) return false;}
        }
        if (fputc('\n', out) == EOF) return false;
        return true;
    }

    fail(ctx, 99, expr->token.line, expr->token.column,
         "expression is not supported yet");
    return false;
}


bool generate_program(Context *ctx, Node *root, FILE *out)
{  
    const Node *function = root->children->node;
    const Node *block = function->left;

    if (fputs(".IFJcode26\nDEFVAR GF@print_arg\n", out) == EOF) return false;
    for (const NodeList *item = block->children; item != NULL; item = item->next)
    {
        const Node *statement = item->node;
        const Node *call = statement->left;
        const Node *arg = call->children->node;
        if (!gen_expr(ctx, arg, out)) return false;
        if (fputs(  "POPS GF@print_arg\n"
                    "WRITE GF@print_arg\n",
                    out) == EOF) return false;
    }
    if (fputs("EXIT int@0\n", out) != EOF) {
        return true;
    }
    return false;
}