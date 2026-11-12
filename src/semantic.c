// Author: Vladimir Kordonskiy
// Login: x264292

#include "semantic.h"
#include "symtable.h"
#include <stdint.h>
#include <string.h>

typedef struct {
  Context *ctx;
  SymbolTable *functions;
  SymbolTable *variables;
  Symbol *current_function;
  bool saw_return;
  size_t next_variable_id;
} Semantic;

typedef struct {
  Type type;
  bool always_returns;
  Node *last;
} BlockResult;

static bool analyze_function(Semantic *s, Symbol *function);

static bool compatible(Type expected, Type actual) {
  return expected == TYPE_UNKNOWN || expected == actual ||
         (expected == TYPE_DOUBLE && actual == TYPE_INT);
}

static void semantic_error(Semantic *s, int code, Node *node,
                           const char *message) {
  fail(s->ctx, code, node->token.line, node->token.column, message);
}

static Type resolve_variable(void *user, Node *node)
{
    Semantic *s = user;
    Symbol *symbol = symtable_find(s->variables,
                                   node->token.text,
                                   node->token.length);

    if (symbol == NULL || symbol->kind != SYMBOL_VARIABLE) {
        return TYPE_UNKNOWN;
    }

    node->declaration = symbol->declaration;
    return symbol->type;
}

static Type analyze_value(Semantic *s, Node *node);

static Symbol *make_symbol(Semantic *s, SymbolKind kind, Type type) {
  Symbol *symbol = mem_alloc(s->ctx, sizeof *symbol);
  if (symbol) {
    symbol->kind = kind;
    symbol->type = type;
  }
  return symbol;
}

static bool add_builtin(Semantic *s, const char *name, Type result,
                        const Type *parameters, size_t count) {
  Symbol *symbol = make_symbol(s, SYMBOL_FUNCTION, result);
  if (!symbol)
    return false;
  symbol->builtin = true;
  symbol->has_explicit_type = true;
  symbol->analysis_state = 2;
  symbol->parameter_count = count;
  if (count) {
    symbol->parameter_types = mem_alloc(s->ctx, count * sizeof(Type));
    if (!symbol->parameter_types)
      return false;
    memcpy(symbol->parameter_types, parameters, count * sizeof(Type));
  }
  if (!symtable_insert(s->ctx, s->functions, name, strlen(name), symbol)) {
    if (!s->ctx->error)
      fail(s->ctx, 99, 0, 0, "duplicate built-in function");
    return false;
  }
  return !s->ctx->error;
}

static bool add_builtins(Semantic *s) {
  const Type any1[] = {TYPE_UNKNOWN};
  const Type string1[] = {TYPE_STRING};
  const Type double1[] = {TYPE_DOUBLE};
  const Type int1[] = {TYPE_INT};
  const Type substring[] = {TYPE_STRING, TYPE_INT, TYPE_INT};
  const Type ord[] = {TYPE_STRING, TYPE_INT};
  return add_builtin(s, "print", TYPE_UNIT, any1, 1) &&
         add_builtin(s, "readLine", TYPE_STRING, NULL, 0) &&
         add_builtin(s, "readInt", TYPE_INT, NULL, 0) &&
         add_builtin(s, "readDouble", TYPE_DOUBLE, NULL, 0) &&
         add_builtin(s, "toStr", TYPE_STRING, any1, 1) &&
         add_builtin(s, "toInt", TYPE_INT, double1, 1) &&
         add_builtin(s, "strLength", TYPE_INT, string1, 1) &&
         add_builtin(s, "subStr", TYPE_STRING, substring, 3) &&
         add_builtin(s, "ord", TYPE_INT, ord, 2) &&
         add_builtin(s, "chr", TYPE_STRING, int1, 1);
}

static bool register_functions(Semantic *s, Node *program) {
  size_t main_count = 0;
  Node *first_main = NULL;
  for (NodeList *item = program->children; item && !s->ctx->error;
       item = item->next) {
    Node *declaration = item->node;
    if (declaration->kind != N_FUNCTION) {
      semantic_error(s, 99, declaration, "non-function at program level");
      return false;
    }
    Symbol *symbol = make_symbol(s, SYMBOL_FUNCTION, declaration->type);
    if (!symbol)
      return false;
    declaration->variable_id = s->next_variable_id;
    s->next_variable_id++;
    symbol->declaration = declaration;
    symbol->is_main = declaration->flag;
    symbol->has_explicit_type = declaration->type != TYPE_UNKNOWN;
    symbol->analysis_state = 0;
    if (symbol->is_main) {
      ++main_count;
      if (!first_main)
        first_main = declaration;
    }
    for (NodeList *param = declaration->children; param; param = param->next)
      ++symbol->parameter_count;
    if (symbol->parameter_count) {
      symbol->parameter_types =
          mem_alloc(s->ctx, symbol->parameter_count * sizeof(Type));
      if (!symbol->parameter_types)
        return false;
      size_t i = 0;
      for (NodeList *param = declaration->children; param; param = param->next)
        symbol->parameter_types[i++] = param->node->type;
    }
    if (!symtable_insert(s->ctx, s->functions, declaration->token.text,
                         declaration->token.length, symbol)) {
      if (!s->ctx->error)
        semantic_error(s, 4, declaration, "function is already defined");
      return false;
    }
  }
  if (s->ctx->error)
    return false;
  if (main_count == 0) {
    Node *where = program;
    semantic_error(s, 3, where, "missing function annotated with @main");
    return false;
  }
  if (main_count > 1) {
    semantic_error(s, 4, first_main,
                   "more than one function is annotated with @main");
    return false;
  }
  for (NodeList *item = program->children; item; item = item->next) {
    Node *declaration = item->node;
    Symbol *symbol = symtable_find_local(s->functions, declaration->token.text,
                                         declaration->token.length);
    if (symbol && symbol->is_main && symbol->parameter_count != 0) {
      semantic_error(s, 5, declaration,
                     "function annotated with @main cannot have parameters");
      return false;
    }
  }
  return true;
}

static Type analyze_call(Semantic *s, Node *call) {
  Symbol *function = symtable_find_local(s->functions, call->token.text,
                                        call->token.length);
  if (!function || function->kind != SYMBOL_FUNCTION) {
    semantic_error(s, 3, call, "undefined function");
    return TYPE_UNKNOWN;
  }
  size_t argc = 0;
  for (NodeList *arg = call->children; arg; arg = arg->next)
    ++argc;
  if (argc != function->parameter_count) {
    semantic_error(s, 5, call, "wrong number of function arguments");
    return TYPE_UNKNOWN;
  }
  size_t index = 0;
  for (NodeList *arg = call->children; arg && !s->ctx->error;
       arg = arg->next, ++index) {
    Type actual = analyze_value(s, arg->node);
    Type expected = function->parameter_types[index];
    if (!s->ctx->error && !compatible(expected, actual))
      semantic_error(s, 5, arg->node,
                     "function argument has an incompatible type");
  }
  call->declaration = function->declaration;
  call->type = function->type;
  return s->ctx->error ? TYPE_UNKNOWN : call->type;
}

static Type analyze_value(Semantic *s, Node *node) {
  if (!node || s->ctx->error)
    return TYPE_UNKNOWN;
  if (node->kind == N_CALL)
    return analyze_call(s, node);
  return expression_type(s->ctx, node, resolve_variable, s, false);
}

static bool add_variable(Semantic *s, SymbolTable *scope, Node *declaration,
                         Type type, bool mutable, bool parameter) {
  if (symtable_find_local(scope, declaration->token.text,
                          declaration->token.length)) {
    semantic_error(s, 4, declaration,
                   "variable is already defined in this block");
    return false;
  }
  Symbol *symbol = make_symbol(s, SYMBOL_VARIABLE, type);
  if (!symbol)
    return false;
  symbol->mutable = mutable;
  symbol->parameter = parameter;
  declaration->variable_id = s->next_variable_id;
  s->next_variable_id++;
  symbol->declaration = declaration;
  return symtable_insert(s->ctx, scope, declaration->token.text,
                         declaration->token.length, symbol);
}

static BlockResult analyze_block(Semantic *s, Node *block, bool new_scope);

static Type analyze_if(Semantic *s, Node *node, bool *always_returns,
                       Type *then_type, Type *else_type) {
  expression_type(s->ctx, node->left, resolve_variable, s, true);
  if (s->ctx->error)
    return TYPE_UNKNOWN;
  SymbolTable *outer = s->variables;
  SymbolTable *then_scope = symtable_create(s->ctx, outer);
  if (!then_scope)
    return TYPE_UNKNOWN;
  s->variables = then_scope;
  BlockResult yes = analyze_block(s, node->right, false);
  s->variables = outer;
  if (s->ctx->error)
    return TYPE_UNKNOWN;
  SymbolTable *else_scope = symtable_create(s->ctx, outer);
  if (!else_scope)
    return TYPE_UNKNOWN;
  s->variables = else_scope;
  BlockResult no = analyze_block(s, node->third, false);
  s->variables = outer;
  if (s->ctx->error)
    return TYPE_UNKNOWN;
  *always_returns = yes.always_returns && no.always_returns;
  *then_type = yes.type;
  *else_type = no.type;
  if (*always_returns)
    return TYPE_UNIT;
  if (yes.always_returns)
    return no.type;
  if (no.always_returns)
    return yes.type;
  if (compatible(yes.type, no.type))
    return yes.type;
  if (compatible(no.type, yes.type))
    return no.type;
  return TYPE_UNKNOWN;
}

static BlockResult analyze_statement(Semantic *s, Node *node) {
  BlockResult result = {TYPE_UNIT, false, node};
  switch (node->kind) {
  case N_VARIABLE: {
    if (symtable_find_local(s->variables, node->token.text,
                            node->token.length)) {
      semantic_error(s, 4, node, "variable is already defined in this block");
      break;
    }
    Type actual = analyze_value(s, node->left);
    if (s->ctx->error)
      break;
    Type declared = node->type;
    if (declared == TYPE_UNKNOWN)
      declared = actual;
    else if (!compatible(declared, actual)) {
      semantic_error(s, 6, node, "initializer type is incompatible");
      break;
    }
    node->type = declared;
    add_variable(s, s->variables, node, declared, node->flag, false);
    break;
  }
  case N_ASSIGN: {
    Symbol *target = symtable_find(s->variables, node->token.text,
                                   node->token.length);
    if (!target) {
      semantic_error(s, 3, node, "undefined variable");
      break;
    }
    if (target->kind != SYMBOL_VARIABLE) {
      semantic_error(s, 3, node, "assignment target is not a variable");
      break;
    }
    if (!target->mutable) {
      semantic_error(s, 7, node, "cannot assign to an immutable variable");
      break;
    }
    node->type = target->type;
    node->declaration = target->declaration;
    Type actual = analyze_value(s, node->left);
    if (!s->ctx->error && !compatible(target->type, actual))
      semantic_error(s, 6, node, "assigned value has an incompatible type");
    break;
  }
  case N_IF: {
    Type yes = TYPE_UNKNOWN, no = TYPE_UNKNOWN;
    result.type = analyze_if(s, node, &result.always_returns, &yes, &no);
    break;
  }
  case N_WHILE: {
    expression_type(s->ctx, node->left, resolve_variable, s, true);
    if (!s->ctx->error) {
      SymbolTable *outer = s->variables;
      SymbolTable *loop_scope = symtable_create(s->ctx, outer);
      if (loop_scope) {
        s->variables = loop_scope;
        (void)analyze_block(s, node->right, false);
        s->variables = outer;
      }
    }
    result.type = TYPE_UNIT;
    break;
  }
  case N_RETURN: {
    s->saw_return = true;
    if (!s->current_function->has_explicit_type) {
      semantic_error(s, 6, node,
                     "return requires an explicit function result type");
      break;
    }
    if (!node->left) {
      if (s->current_function->type != TYPE_UNIT)
        semantic_error(s, 6, node,
                       "return without a value requires Unit result type");
    } else {
      Type actual = analyze_value(s, node->left);
      if (!s->ctx->error && s->current_function->type != TYPE_UNIT &&
          !compatible(s->current_function->type, actual))
        semantic_error(s, 6, node, "return value has an incompatible type");
    }
    result.type = TYPE_UNIT;
    result.always_returns = true;
    break;
  }
  case N_EXPR_STMT:
    result.type = analyze_value(s, node->left);
    break;
  default:
    semantic_error(s, 99, node, "unexpected AST node in statement");
    break;
  }
  return result;
}

static BlockResult analyze_block(Semantic *s, Node *block, bool new_scope) {
  BlockResult result = {TYPE_UNIT, false, NULL};
  if (!block || block->kind != N_BLOCK) {
    semantic_error(s, 99, block ? block : s->current_function->declaration,
                   "expected block AST");
    return result;
  }
  SymbolTable *outer = s->variables;
  if (new_scope) {
    s->variables = symtable_create(s->ctx, outer);
    if (!s->variables)
      return result;
  }
  bool terminated = false;
  for (NodeList *item = block->children; item && !s->ctx->error;
       item = item->next) {
    BlockResult statement = analyze_statement(s, item->node);
    if (!terminated) {
      result.type = statement.type;
      result.last = statement.last;
      result.always_returns = statement.always_returns;
      terminated = statement.always_returns;
    }
  }
  if (new_scope)
    s->variables = outer;
  return result;
}

/* Walk iteratively so long expressions cannot exhaust the C stack. */
static bool analyze_dependencies(Semantic *s, Symbol *function) {
  Node *root = function->declaration->left;
  size_t count = 0, capacity = 64;
  Node **stack = mem_alloc(s->ctx, capacity * sizeof *stack);
  if (!stack)
    return false;
  stack[count++] = root;
  while (count && !s->ctx->error) {
    Node *node = stack[--count];
    if (!node)
      continue;
    if (node->kind == N_CALL) {
      Symbol *callee = symtable_find_local(s->functions, node->token.text,
                                           node->token.length);
      if (!callee) {
        semantic_error(s, 3, node, "undefined function");
        break;
      }
      if (callee->kind == SYMBOL_FUNCTION && !callee->builtin &&
          !callee->has_explicit_type) {
        if (callee->analysis_state == 1) {
          semantic_error(s, 6, node,
                         "recursive functions require explicit result types");
          break;
        }
        if (callee->analysis_state == 0 && !analyze_function(s, callee))
          break;
      }
    }
    size_t child_count = 0;
    for (NodeList *child = node->children; child; child = child->next)
      ++child_count;
    if (count > SIZE_MAX - 3 || child_count > SIZE_MAX - count - 3) {
      semantic_error(s, 99, node, "semantic AST stack overflow");
      break;
    }
    size_t needed = count + 3 + child_count;
    if (needed > capacity) {
      size_t grown_capacity = capacity;
      while (grown_capacity < needed) {
        if (grown_capacity > SIZE_MAX / 2 / sizeof *stack) {
          semantic_error(s, 99, node, "semantic AST stack overflow");
          break;
        }
        grown_capacity *= 2;
      }
      if (s->ctx->error)
        break;
      Node **grown = mem_alloc(s->ctx, grown_capacity * sizeof *grown);
      if (!grown)
        break;
      memcpy(grown, stack, count * sizeof *grown);
      stack = grown;
      capacity = grown_capacity;
    }
    if (node->left)
      stack[count++] = node->left;
    if (node->right)
      stack[count++] = node->right;
    if (node->third)
      stack[count++] = node->third;
    for (NodeList *child = node->children; child; child = child->next)
      stack[count++] = child->node;
  }
  return !s->ctx->error;
}

static bool analyze_function(Semantic *s, Symbol *function) {
  if (!function || function->builtin || function->analysis_state == 2)
    return true;
  if (function->analysis_state == 1) {
    if (!function->has_explicit_type) {
      semantic_error(s, 6, function->declaration,
                     "recursive functions require explicit result types");
      return false;
    }
    return true;
  }
  function->analysis_state = 1;
  if (!analyze_dependencies(s, function))
    return false;

  Symbol *outer_function = s->current_function;
  SymbolTable *outer_scope = s->variables;
  bool old_saw_return = s->saw_return;
  SymbolTable *scope = symtable_create(s->ctx, NULL);
  if (!scope)
    return false;
  s->variables = scope;
  s->current_function = function;
  s->saw_return = false;
  Node *declaration = function->declaration;
  for (NodeList *param = declaration->children; param && !s->ctx->error;
       param = param->next)
    add_variable(s, scope, param->node, param->node->type, false, true);

  BlockResult body = {TYPE_UNKNOWN, false, declaration->left};
  if (!s->ctx->error) {
    if (declaration->left->kind == N_BLOCK)
      body = analyze_block(s, declaration->left, false);
    else
      body.type = analyze_value(s, declaration->left);
  }

  if (!s->ctx->error && function->is_main && body.type != TYPE_UNIT &&
      !body.always_returns && function->type != TYPE_UNIT) {
    semantic_error(s, 6, declaration, "@main function must return Unit");
  }
  if (!s->ctx->error && !function->has_explicit_type && s->saw_return)
    semantic_error(s, 6, declaration,
                   "functions containing return need an explicit result type");

  if (!s->ctx->error && declaration->left->kind == N_BLOCK && body.last &&
      body.last->kind == N_IF && !body.always_returns) {
    if (function->has_explicit_type && function->type == TYPE_UNIT) {
      /* An explicitly Unit function discards branch values. */
    } else if (!function->has_explicit_type && body.type == TYPE_UNIT) {
      function->type = TYPE_UNIT;
    } else {
      semantic_error(
          s, 6, body.last,
          "a final if must return on every branch or have Unit branches");
    }
  }

  if (!s->ctx->error && !function->has_explicit_type) {
    function->type = body.type;
    declaration->type = body.type;
  }
  if (!s->ctx->error && function->is_main && function->type != TYPE_UNIT)
    semantic_error(s, 6, declaration, "@main function must return Unit");
  if (!s->ctx->error && function->has_explicit_type &&
      function->type != TYPE_UNIT && !body.always_returns &&
      !compatible(function->type, body.type))
    semantic_error(s, 6, declaration,
                   "function body result is incompatible with its result type");
  if (!s->ctx->error && !function->has_explicit_type &&
      function->type == TYPE_UNKNOWN)
    semantic_error(s, 6, declaration, "could not infer function result type");

  s->variables = outer_scope;
  s->current_function = outer_function;
  s->saw_return = old_saw_return;
  if (!s->ctx->error)
    function->analysis_state = 2;
  return !s->ctx->error;
}

bool semantic_analyze(Context *ctx, Node *program) {
  if (!ctx || !program || program->kind != N_PROGRAM || ctx->error)
    return false;
  Semantic semantic = {0};
  semantic.ctx = ctx;
  semantic.functions = symtable_create(ctx, NULL);
  if (!semantic.functions || !add_builtins(&semantic) ||
      !register_functions(&semantic, program))
    return false;
  for (NodeList *item = program->children; item && !ctx->error;
       item = item->next) {
    Symbol *function = symtable_find_local(
        semantic.functions, item->node->token.text, item->node->token.length);
    if (!analyze_function(&semantic, function))
      break;
  }
  return !ctx->error;
}
