// Author:  Lukáš Dvořák
// Login:   xdvora4d

#include <stdlib.h>
#include <string.h>
#include "generator.h"
#include "utils.h"

static bool gen_block(Context *ctx, const Node *block, FILE *out, unsigned *next_label);

static bool gen_declarations(Context *ctx, const Node *block, FILE *out)
{
    for (const NodeList *item = block->children; item != NULL; item = item->next) 
    {
        const Node *statement = item->node;
        if (statement->kind == N_VARIABLE)
            {if (fprintf(out, "DEFVAR LF@var_%zu\n", statement->variable_id) < 0) return false;}

        if (statement->kind == N_IF) 
        {
            if (!gen_declarations(ctx, statement->right, out)) return false;
            if (!gen_declarations(ctx, statement->third, out)) return false;
        }
        if (statement->kind == N_WHILE) 
        {
            if (!gen_declarations(ctx, statement->right, out)) return false;
        }
    }

    return true;
}
static bool gen_expr(Context *ctx, const Node *expr, FILE *out)
{
    // Handle integer literals
    if (expr->kind == N_INTEGER) 
    {
        if (fputs("PUSHS int@", out) == EOF)        return false;

        // Write the integer value to the output, ignoring underscores
        for (size_t i = 0; i < expr->token.length; i++) 
        {
            char c = expr->token.text[i];
            if (c != '_' && fputc(c, out) == EOF)   return false;
        }
        if (fputc('\n', out) == EOF) return false;
        return true;
    }
    // Handle unary minus for integer and double types
    if (expr->kind == N_UNARY && expr->token.kind == T_MINUS) 
    {
        if (expr->type == TYPE_DOUBLE) 
            {if (fputs("PUSHS float@0x0p+0\n", out) == EOF)     return false;}
        else
            {if (fputs("PUSHS int@0\n", out) == EOF)            return false;}
        if (!gen_expr(ctx, expr->right, out))                   return false;
        if (fputs("SUBS\n", out) == EOF)                        return false;
        return true;
    }
    // Handle string literals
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
    // Handle variable references
    if (expr->kind == N_NAME) 
    {
        if (expr->declaration == NULL) 
        {
            fail(ctx, 99, expr->token.line, expr->token.column,
                "variable declaration is missing");                                 return false;
        }
        if (fprintf(out, "PUSHS LF@var_%zu\n", expr->declaration->variable_id) < 0) return false;
        return true;
    }
    // Handle binary operations for integer types
    if (expr->kind == N_BINARY && 
        expr->type == TYPE_BOOL &&
        (expr->left->type == TYPE_INT || expr->left->type == TYPE_DOUBLE) &&
        (expr->right->type == TYPE_INT || expr->right->type == TYPE_DOUBLE))
    {
        bool use_double = expr->left->type == TYPE_DOUBLE || expr->right->type == TYPE_DOUBLE;
        const char *instruction;

        switch (expr->token.kind) 
        {
            case T_LT: instruction =    "LTS\n";        break;
            case T_GT: instruction =    "GTS\n";        break;
            case T_EQ: instruction =    "EQS\n";        break;
            case T_NE: instruction =    "EQS\nNOTS\n";  break;
            case T_LE: instruction =    "LTS\n"
                                        "PUSHS GF@compare_left\n"
                                        "PUSHS GF@compare_right\n"
                                        "EQS\nORS\n";   break;
            case T_GE: instruction =    "GTS\n"
                                        "PUSHS GF@compare_left\n"
                                        "PUSHS GF@compare_right\n"
                                        "EQS\nORS\n";   break;
            default:
                fail(ctx, 99, expr->token.line, expr->token.column,
                    "comparison is not supported yet"); return false;
        }

        if (!gen_expr(ctx, expr->left, out))            return false;

        if (use_double && expr->left->type == TYPE_INT) 
            {if (fputs("INT2FLOATS\n", out) == EOF)     return false;}
        if (!gen_expr(ctx, expr->right, out))           return false;

        if (use_double && expr->right->type == TYPE_INT)
            {if (fputs("INT2FLOATS\n", out) == EOF)     return false;}

        if (fputs(  "POPS GF@compare_right\n"
                    "POPS GF@compare_left\n"
                    "PUSHS GF@compare_left\n"
                    "PUSHS GF@compare_right\n", 
                    out) == EOF)                        return false;

        if (fputs(instruction, out) == EOF)             return false;
        return true;
    }
    // Handle double literals
    if (expr->kind == N_DOUBLE) 
    {
        char *text = mem_alloc(ctx, expr->token.length + 1);
        if (text == NULL) return false;

        size_t length = 0;
        // Remove underscores from the double literal
        for (size_t i = 0; i < expr->token.length; i++) 
        {
            if (expr->token.text[i] != '_') 
            {
                text[length++] = expr->token.text[i];
            }
        }
        // Remove trailing 'd' or 'D' if present
        if (length > 0 && (text[length - 1] == 'd' || text[length - 1] == 'D')) 
        {
            length--;
        }

        text[length] = '\0';
        double value = strtod(text, NULL);
        if (fprintf(out, "PUSHS float@%a\n", value) < 0) return false;
        return true;
    }
    // Handle string concatenation
    if (expr->kind == N_BINARY && 
        expr->type == TYPE_STRING && 
        expr->token.kind == T_PLUS) 
    {
        if (!gen_expr(ctx, expr->left, out))    return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs(  "POPS GF@concat_right\n"
                    "POPS GF@concat_left\n"
                    "CONCAT GF@concat_left GF@concat_left GF@concat_right\n"
                    "PUSHS GF@concat_left\n",
                    out) == EOF)                return false;
        return true;
    }
    // Handle boolean comparisons for integer types
    if  (expr->kind == N_BINARY && 
        expr->type == TYPE_BOOL &&
        (((expr->left->type == TYPE_INT || expr->left->type == TYPE_DOUBLE) &&
        (expr->right->type == TYPE_INT || expr->right->type == TYPE_DOUBLE)) || (expr->left->type == TYPE_STRING && expr->right->type == TYPE_STRING)))
    {
        const char *instruction;
        switch (expr->token.kind) 
        {
            case T_LT: instruction = "LTS\n";        break;
            case T_GT: instruction = "GTS\n";        break;
            case T_EQ: instruction = "EQS\n";        break;
            case T_NE: instruction = "EQS\nNOTS\n";  break;
            case T_LE: instruction = "GTS\nNOTS\n";  break;
            case T_GE: instruction = "LTS\nNOTS\n";  break;
            default: 
                fail(ctx, 99, expr->token.line, expr->token.column, "comparison is not supported yet"); return false;
        }
        if (!gen_expr(ctx, expr->left, out))    return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs(instruction, out) == EOF)     return false;

        return true;
    }
    // Handle arithmetic operations for integer and double types
    if  (expr->kind == N_BINARY &&
        (expr->type == TYPE_INT || expr->type == TYPE_DOUBLE)) 
    {
        bool use_double = expr->type == TYPE_DOUBLE;
        const char *instruction;

        switch (expr->token.kind) 
        {
            case T_PLUS:                    instruction = "ADDS\n"; break;
            case T_MINUS:                   instruction = "SUBS\n"; break;
            case T_STAR:                    instruction = "MULS\n"; break;
            case T_SLASH:   if (use_double) instruction = "DIVS\n";
                            else            instruction = "IDIVS\n";
                                                                    break;
            default:
                fail(ctx, 99, expr->token.line, expr->token.column,
                    "arithmetic operator is not supported yet");
                return false;
        }
        // Generate code for the left and right operands
        if (!gen_expr(ctx, expr->left, out))            return false;
        if (use_double && expr->left->type == TYPE_INT)
            {if (fputs("INT2FLOATS\n", out) == EOF)     return false;}
        if (!gen_expr(ctx, expr->right, out))           return false;
        if (use_double && expr->right->type == TYPE_INT)
            {if (fputs("INT2FLOATS\n", out) == EOF)     return false;}
        if (fputs(instruction, out) == EOF)             return false;
        return true;
    }
    // support unit values
    if (expr->kind == N_UNIT) 
    {
        if (fputs("PUSHS nil@nil\n", out) == EOF) return false;
        return true;
    }
    //support comparisons of unit values
    if (expr->kind == N_BINARY &&
        expr->left->type == TYPE_UNIT &&
        expr->right->type == TYPE_UNIT &&
        (expr->token.kind == T_EQ || expr->token.kind == T_NE)) 
    {
        if (!gen_expr(ctx, expr->left, out))  return false;
        if (!gen_expr(ctx, expr->right, out)) return false;
        if (fputs("EQS\n", out) == EOF)       return false;
        if (expr->token.kind == T_NE)
            {if (fputs("NOTS\n", out) == EOF) return false;}
        return true;
    }
    // handle printing unit values
    if (expr->kind == N_CALL &&
        expr->token.length == 5 &&
        memcmp(expr->token.text, "print", 5) == 0) 
    {
        const Node *arg = expr->children->node;
        if (!gen_expr(ctx, arg, out))                           return false;
        if (fputs("POPS GF@print_arg\n", out) == EOF)           return false;
        if (arg->type == TYPE_UNIT)
            {if (fputs("WRITE string@()\n", out) == EOF)        return false;}
        else
            {if (fputs("WRITE GF@print_arg\n", out) == EOF)     return false;}
        if (fputs("PUSHS nil@nil\n", out) == EOF)               return false;
        return true;
    }
    // Handle function calls for user-defined functions
    if (expr->kind == N_CALL && expr->declaration != NULL) 
    {
        const Node *function = expr->declaration;
        const NodeList *parameter = function->children;
        size_t count = 0;
        // Generate code for each argument and check for type conversions
        for (const NodeList *arg = expr->children; arg != NULL; arg = arg->next, parameter = parameter->next) 
        {
            if (!gen_expr(ctx, arg->node, out))                         return false;
            if (parameter->node->type == TYPE_DOUBLE && arg->node->type == TYPE_INT) 
                {if (fputs("INT2FLOATS\n", out) == EOF)                 return false;}
            count++;
        }

        if (fputs("CREATEFRAME\n", out) == EOF)                         return false;
        // Push arguments onto the stack in reverse order
        for (size_t i = count; i > 0; i--) 
        {
            if (fprintf(out,    "DEFVAR TF@arg_%zu\n"
                                "POPS TF@arg_%zu\n",
                                i - 1, i - 1) < 0)                      return false;
        }
        if (fprintf(out, "CALL $fn_%s\n", function->token.text) < 0)    return false;
        return true;
    }
    // Handle function calls
    // ------------------------------------------------------------------------------------------------
    // call built-in function for string length
    if (expr->kind == N_CALL &&
        expr->token.length == 9 &&
        memcmp(expr->token.text, "strLength", 9) == 0) 
    {
        const Node *arg = expr->children->node;
        if (!gen_expr(ctx, arg, out))                           return false;
        if (fputs(  "POPS GF@builtin_value\n"
                    "STRLEN GF@builtin_value GF@builtin_value\n"
                    "PUSHS GF@builtin_value\n", out) == EOF)    return false;
        return true;
    }
    // Handle built-in function calls for converting double to int
    if (expr->kind == N_CALL &&
        expr->token.length == 5 &&
        memcmp(expr->token.text, "toInt", 5) == 0) 
    {
        const Node *arg = expr->children->node;
        if (!gen_expr(ctx, arg, out))           return false;
        if (fputs("FLOAT2INTS\n", out) == EOF)  return false;
        return true;
    }
    // converts ASCII code to character
    if (expr->kind == N_CALL &&
        expr->token.length == 3 &&
        memcmp(expr->token.text, "chr", 3) == 0) {

        const Node *arg = expr->children->node;
        if (!gen_expr(ctx, arg, out)) return false;
        if (fputs("INT2CHARS\n", out) == EOF) return false;
        return true;
    }
    // converts value to string representation
    if (expr->kind == N_CALL &&
        expr->token.length == 5 &&
        memcmp(expr->token.text, "toStr", 5) == 0) {

        const Node *arg = expr->children->node;
        const char *instruction;
        switch (arg->type) 
        {
            case TYPE_INT:      instruction =   "INT2STRS\n";               break;
            case TYPE_DOUBLE:   instruction =   "FLOAT2STRS\n";             break;
            case TYPE_STRING:   instruction =   "";                         break;
            case TYPE_UNIT:     instruction =   "POPS GF@builtin_value\n"
                                                "PUSHS string@()\n";
                                                                            break;
            default:    fail(ctx, 99, arg->token.line, arg->token.column,
                            "toStr argument type is not supported");        return false;
        }

        if (!gen_expr(ctx, arg, out))       return false;
        if (fputs(instruction, out) == EOF) return false;
        return true;
    }
    // readLine()
    if (expr->kind == N_CALL &&
        expr->token.length == 8 &&
        memcmp(expr->token.text, "readLine", 8) == 0) 
    {
        if (fputs("CALL $builtin_readLine\n", out) == EOF)      return false;
        return true;
    }
    // readInt()
    if (expr->kind == N_CALL &&
        expr->token.length == 7 &&
        memcmp(expr->token.text, "readInt", 7) == 0) {

        if (fputs("CALL $builtin_readInt\n", out) == EOF)       return false;
        return true;
    }
    // readDouble()
    if (expr->kind == N_CALL &&
        expr->token.length == 10 &&
        memcmp(expr->token.text, "readDouble", 10) == 0) 
    {
        if (fputs("CALL $builtin_readDouble\n", out) == EOF)    return false;
        return true;
    }
    // ord(text, index)
    if (expr->kind == N_CALL &&
        expr->token.length == 3 &&
        memcmp(expr->token.text, "ord", 3) == 0) 
    {
        const Node *text = expr->children->node;
        const Node *index = expr->children->next->node;

        if (!gen_expr(ctx, text, out))                          return false;
        if (!gen_expr(ctx, index, out))                         return false;
        if (fputs("CALL $builtin_ord\n", out) == EOF)           return false;
        return true;
    }
    // subStr(text, index, end)
    if (expr->kind == N_CALL &&
        expr->token.length == 6 &&
        memcmp(expr->token.text, "subStr", 6) == 0) 
    {
        const NodeList *args = expr->children;
        if (!gen_expr(ctx, args->node, out))                    return false;
        if (!gen_expr(ctx, args->next->node, out))              return false;
        if (!gen_expr(ctx, args->next->next->node, out))        return false;
        if (fputs("CALL $builtin_subStr\n", out) == EOF)        return false;
        return true;
    }
    

    fail(ctx, 99, expr->token.line, expr->token.column,
         "expression is not supported yet");
    return false;
}
static bool gen_statement(Context *ctx, const Node *statement, FILE *out, unsigned *next_label)
{   
    // Handle if statements
    if (statement->kind == N_IF) 
    {
        unsigned label = *next_label;
        (*next_label)++;

        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fputs("PUSHS bool@false\n", out) == EOF)                        return false;
        if (fprintf(out, "JUMPIFEQS $else_%u\n", label) < 0)                return false;
        if (!gen_block(ctx, statement->right, out, next_label))             return false;
        if (fprintf(out, "JUMP $endif_%u\n"
                         "LABEL $else_%u\n", label, label) < 0)             return false;
        if (!gen_block(ctx, statement->third, out, next_label))             return false;
        if (fprintf(out, "LABEL $endif_%u\n", label) < 0)                   return false;
        return true;
    }
    // Handle while loops
    if (statement->kind == N_WHILE) 
    {
        unsigned label = *next_label;
        (*next_label)++;

        if (fprintf(out, "LABEL $while_%u\n", label) < 0)                   return false;
        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fputs("PUSHS bool@false\n", out) == EOF)                        return false;
        if (fprintf(out, "JUMPIFEQS $endwhile_%u\n", label) < 0)            return false;
        if (!gen_block(ctx, statement->right, out, next_label))             return false;
        if (fprintf(out, "JUMP $while_%u\n"
                         "LABEL $endwhile_%u\n", label, label) < 0)         return false;

        return true;
    }
    /// Handle variable declarations and assignments
    if (statement->kind == N_VARIABLE) 
    {
        if (!gen_expr(ctx, statement->left, out))                                       return false;

        if (statement->type == TYPE_DOUBLE && statement->left->type == TYPE_INT) 
            {if (fputs("INT2FLOATS\n", out) == EOF)                                     return false;}

        if (fprintf(out, "POPS LF@var_%zu\n", statement->variable_id) < 0)              return false;
        return true;
    }
    // Handle assignments
    if (statement->kind == N_ASSIGN) 
    {
        if (!gen_expr(ctx, statement->left, out))                                       return false;

        if (statement->type == TYPE_DOUBLE && statement->left->type == TYPE_INT)
            {if (fputs("INT2FLOATS\n", out) == EOF)                                     return false;}

        if (statement->declaration == NULL) 
        {
            fail(ctx, 99, statement->token.line, statement->token.column,
                "assignment declaration is missing");                                   return false;
        }

        if (fprintf(out, "POPS LF@var_%zu\n", statement->declaration->variable_id) < 0) return false;
        return true;
    }
    // Handle return statements
    if (statement->kind == N_RETURN)
    {
        const Node *function = statement->declaration;

        if (function == NULL)
        {
            fail(ctx, 99, statement->token.line, statement->token.column,
                "return has no function");              return false;
        }

        if (statement->left != NULL)
        {
            if (!gen_expr(ctx, statement->left, out))   return false;

            if (statement->type == TYPE_DOUBLE && statement->left->type == TYPE_INT)
                {if (fputs("INT2FLOATS\n", out) == EOF) return false;}
            if (statement->type == TYPE_UNIT)
            {
                if (fputs(  "POPS GF@builtin_value\n"
                            "PUSHS nil@nil\n", 
                            out) == EOF)                return false;
            }
        }
        else
            {if (fputs("PUSHS nil@nil\n", out) == EOF)                      return false;}
        if (fprintf(out, "JUMP $return_%s\n", function->token.text) < 0)    return false;

        return true;
    }
    // support standolone expressions as statements
    if (statement->kind == N_EXPR_STMT && statement->left != NULL)
    {
        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fputs("POPS GF@builtin_value\n", out) == EOF)                   return false;
        return true;
    }

    fail(ctx, 99, statement->token.line, statement->token.column,
        "statement is not supported yet");                                  return false;
}
static bool gen_block(Context *ctx, const Node *block, FILE *out, unsigned *next_label)
{
    if (block == NULL || block->kind != N_BLOCK) 
    {
        fail(ctx, 99, 0, 0, "expected a block");
        return false;
    }

    for (const NodeList *item = block->children; item != NULL; item = item->next) 
    {
        if (!gen_statement(ctx, item->node, out, next_label)) return false;
    }

    return true;
}
static bool gen_function(Context *ctx, const Node *function, FILE *out, unsigned *next_label)
{
    const Node *body = function->left;
    Type result_type = TYPE_UNIT;
    if (fprintf(out, "LABEL $fn_%s\n", function->token.text) < 0)   return false;
    if (fputs("PUSHFRAME\n", out) == EOF)                           return false;

    size_t index = 0;
    // Generate code for function parameters and assign them to local variables
    for (const NodeList *parameter = function->children; parameter != NULL; parameter = parameter->next, index++)
    {
        if (fprintf(out,    "DEFVAR LF@var_%zu\n"
                            "MOVE LF@var_%zu LF@arg_%zu\n",
                            parameter->node->variable_id,
                            parameter->node->variable_id,
                            index) < 0)                             return false;
    }
    if (body->kind == N_BLOCK) 
    {
        if (!gen_declarations(ctx, body, out)) return false;
        bool has_result = false;

        // Generate code for each statement in the block
        for (const NodeList *item = body->children; item != NULL; item = item->next)
        {
            const Node *statement = item->node;

            if (item->next == NULL && statement->kind == N_EXPR_STMT)
            {
                if (!gen_expr(ctx, statement->left, out))               return false;
                result_type = statement->left->type;
                has_result = true;
            }
            else
                {if (!gen_statement(ctx, statement, out, next_label))   return false;}
        }
        if (!has_result)
            {if (fputs("PUSHS nil@nil\n", out) == EOF)                  return false;}
    }
    else 
    {
        if (!gen_expr(ctx, body, out))                                  return false;
        result_type = body->type;
    }

    if (function->type == TYPE_DOUBLE && result_type == TYPE_INT)
        {if (fputs("INT2FLOATS\n", out) == EOF)                         return false;}
    if (function->type == TYPE_UNIT)
    {
        if (fputs(  "POPS GF@builtin_value\n"
                    "PUSHS nil@nil\n", 
                    out) == EOF)                                        return false;
    }
    if (fprintf(out, "LABEL $return_%s\n", function->token.text) < 0)   return false;
    if (fputs("POPFRAME\nRETURN\n", out) == EOF)                        return false;
    return true;
}
bool generate_program(Context *ctx, Node *root, FILE *out)
{  
    // Find the entry function
    const Node *function = NULL;
    for (const NodeList *item = root->children; item != NULL; item = item->next) 
    {
        if (item->node->kind == N_FUNCTION && item->node->flag) 
        {
            function = item->node;
            break;
        }
    }

    if (function == NULL) 
    { 
        fail(ctx, 99, 0, 0, "entry function not found");
        return false;
    }

    
    if (fputs(".IFJcode26\nDEFVAR GF@print_arg\n", out) == EOF) return false;
    if (fputs(  "DEFVAR GF@compare_left\n"
                "DEFVAR GF@compare_right\n", out) == EOF)       return false; //temporary variables for comparison operations
    if (fputs("DEFVAR GF@builtin_check\n", out) == EOF)         return false; //temporary variable for built-in function argument type checking
    if (fputs("DEFVAR GF@builtin_value\n", out) == EOF)         return false; //temporary variable for built-in function return values
    if (fputs(  "DEFVAR GF@concat_left\n"
                "DEFVAR GF@concat_right\n",
                out) == EOF)                                    return false; //temporary variables for string concatenation
    if (fputs("DEFVAR GF@builtin_text\n"
          "DEFVAR GF@builtin_index\n"
          "DEFVAR GF@builtin_length\n", out) == EOF)            return false; //temporary variables for built-in function ord()
    if (fputs("DEFVAR GF@builtin_end\n"
          "DEFVAR GF@builtin_character\n", out) == EOF)         return false; //temporary variables for built-in function subStr()
    unsigned next_label = 0;
    const Node *body = function->left;
    
    if (fputs(  "CREATEFRAME\n"
                "PUSHFRAME\n", 
                out) == EOF)                                    return false;
    if (body->kind == N_BLOCK) 
    {
        if (!gen_declarations(ctx, body, out))                  return false;
        if (!gen_block(ctx, body, out, &next_label))            return false;
    } 
    else 
    {
        if (!gen_expr(ctx, body, out))                          return false;
        if (fputs("POPS GF@builtin_value\n", out) == EOF)       return false;
    }

    if (fprintf(out, "LABEL $return_%s\n", function->token.text) < 0)   return false;
    if (fputs("POPFRAME\nEXIT int@0\n", out) == EOF)                    return false;
    // Handle built-in function for reading a line from input
    if (fputs(  "LABEL $builtin_readLine\n"
                "READ GF@builtin_value string\n"
                "JUMPIFNEQ $builtin_readLine_done GF@builtin_value nil@nil\n"
                "MOVE GF@builtin_value string@\n"
                "LABEL $builtin_readLine_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n", 
                out) == EOF)                                    return false;
    // Handle built-in function for reading an integer from input
    if (fputs(  "LABEL $builtin_readInt\n"
                "READ GF@builtin_value int\n"
                "JUMPIFEQ $builtin_readInt_invalid GF@builtin_value nil@nil\n"

                "LT GF@builtin_check GF@builtin_value int@-2147483648\n"
                "JUMPIFEQ $builtin_readInt_invalid GF@builtin_check bool@true\n"

                "GT GF@builtin_check GF@builtin_value int@2147483647\n"
                "JUMPIFEQ $builtin_readInt_invalid GF@builtin_check bool@true\n"

                "JUMP $builtin_readInt_done\n"
                "LABEL $builtin_readInt_invalid\n"
                "MOVE GF@builtin_value int@0\n"

                "LABEL $builtin_readInt_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n",
                out) == EOF)                                    return false;
    // Handle built-in function for reading a double from input
    if (fputs(  "LABEL $builtin_readDouble\n"
                "READ GF@builtin_value float\n"
                "JUMPIFNEQ $builtin_readDouble_done GF@builtin_value nil@nil\n"
                "MOVE GF@builtin_value float@0x0p+0\n"
                "LABEL $builtin_readDouble_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n", 
                out) == EOF)                                    return false;
    // Handle built-in function for ord(text, index)
    if (fputs(  "LABEL $builtin_ord\n"
                "POPS GF@builtin_index\n"
                "POPS GF@builtin_text\n"

                "LT GF@builtin_check GF@builtin_index int@0\n"
                "JUMPIFEQ $builtin_ord_invalid GF@builtin_check bool@true\n"

                "STRLEN GF@builtin_length GF@builtin_text\n"
                "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
                "JUMPIFEQ $builtin_ord_invalid GF@builtin_check bool@false\n"

                "STRI2INT GF@builtin_value GF@builtin_text GF@builtin_index\n"
                "JUMP $builtin_ord_done\n"

                "LABEL $builtin_ord_invalid\n"
                "MOVE GF@builtin_value int@-1\n"

                "LABEL $builtin_ord_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n", 
                out) == EOF)                                    return false;
    // Handle built-in function for substring extraction
    if (fputs(  "LABEL $builtin_subStr\n"
                "POPS GF@builtin_end\n"
                "POPS GF@builtin_index\n"
                "POPS GF@builtin_text\n"
                "STRLEN GF@builtin_length GF@builtin_text\n"

                "LT GF@builtin_check GF@builtin_index int@0\n"
                "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

                "LT GF@builtin_check GF@builtin_end int@0\n"
                "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

                "GT GF@builtin_check GF@builtin_index GF@builtin_end\n"
                "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

                "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
                "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@false\n"

                "GT GF@builtin_check GF@builtin_end GF@builtin_length\n"
                "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

                "MOVE GF@builtin_value string@\n"
                "LABEL $builtin_subStr_loop\n"
                "JUMPIFEQ $builtin_subStr_done GF@builtin_index GF@builtin_end\n"
                "GETCHAR GF@builtin_character GF@builtin_text GF@builtin_index\n"
                "CONCAT GF@builtin_value GF@builtin_value GF@builtin_character\n"
                "ADD GF@builtin_index GF@builtin_index int@1\n"
                "JUMP $builtin_subStr_loop\n"

                "LABEL $builtin_subStr_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n"

                "LABEL $builtin_subStr_invalid\n"
                "EXIT int@40\n", 
                out) == EOF)                                    return false;
    for (const NodeList *item = root->children; item != NULL; item = item->next) 
    {
        if (!item->node->flag)
            {if (!gen_function(ctx, item->node, out, &next_label)) return false;}
    }

    return true;
}