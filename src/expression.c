// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <string.h>

// Kategorie operátorů; hodnoty jsou indexy do tabulky priorit.
enum { C_END, C_LP, C_UNARY, C_MUL, C_ADD, C_CMP, C_EQ, C_COUNT };
// Tabulka priorit: řádek je operátor na vrcholu zásobníku, sloupec příchozí operátor
// (pořadí podle výčtu kategorií). '<' = vložit na zásobník, '>' = redukovat,
// '=' = uzavření závorky nebo konec výrazu, 'x' = nepovolené řetězení porovnání.
static const char precedence[C_COUNT][C_COUNT] = {
    {'=', '<', '<', '<', '<', '<', '<'},
    {'=', '<', '<', '<', '<', '<', '<'},
    {'>', '<', '<', '>', '>', '>', '>'},
    {'>', '<', '<', '>', '>', '>', '>'},
    {'>', '<', '<', '<', '>', '>', '>'},
    {'>', '<', '<', '<', '<', 'x', 'x'},
    {'>', '<', '<', '<', '<', 'x', 'x'}};

// Položka zásobníku operátorů: token, kategorie a u levé závorky počet hodnot
// na zásobníku v okamžiku jejího otevření (base).
typedef struct {
    Token token;
    int category;
    size_t base;
} Operator;

// Zásobník hodnot (uzlů výrazu) a zásobník operátorů se stejnou kapacitou.
typedef struct {
    Node **values;
    Operator *operators;
    size_t vn, on, capacity;
} ExprStack;

/**
 * @brief Zajistí volné místo na obou zásobnících výrazu.
 *
 * Pokud je místo k dispozici, nic se nedělá. Jinak se kapacita zdvojnásobí
 * (počáteční hodnota je 16), nová pole se alokují přes mem_alloc a dosavadní
 * obsah se do nich zkopíruje. Při přetečení kapacity nebo chybě alokace
 * funkce nastaví chybu a vrací false.
 *
 * @param p Parser, přes který se přistupuje ke kontextu.
 * @param s Zásobníky výrazu.
 * @return bool true, pokud je místo k dispozici.
 */
static bool reserve(Parser *p, ExprStack *s) {
    if (s->vn < s->capacity && s->on < s->capacity)
        return true;
    // Nová kapacita: dvojnásobek, nebo 16 při prvním použití.
    size_t n = s->capacity ? s->capacity * 2 : 16;
    if (n < s->capacity || n > SIZE_MAX / sizeof(Operator)) {
        fail(p->ctx, 99, 0, 0, "expression stack overflow");
        return false;
    }
    Node **v = mem_alloc(p->ctx, n * sizeof *v);
    Operator *o = mem_alloc(p->ctx, n * sizeof *o);
    if (!v || !o)
        return false;
    // Přenesení již uložených položek do nových polí.
    if (s->vn)
        memcpy(v, s->values, s->vn * sizeof *v);
    if (s->on)
        memcpy(o, s->operators, s->on * sizeof *o);
    s->values = v;
    s->operators = o;
    s->capacity = n;
    return true;
}

/**
 * @brief Převede druh tokenu na kategorii binárního operátoru.
 *
 * Násobení a dělení patří do C_MUL, sčítání a odčítání do C_ADD, relace
 * do C_CMP a rovnost do C_EQ. Ostatní tokeny vracejí C_END.
 *
 * @param k Druh tokenu.
 * @return int Kategorie operátoru, nebo C_END pro token, který není binárním operátorem.
 */
static int category(TokenKind k) {
    switch (k) {
    case T_STAR:
    case T_SLASH:
        return C_MUL;
    case T_PLUS:
    case T_MINUS:
      return C_ADD;
    case T_LT:
    case T_LE:
    case T_GT:
    case T_GE:
        return C_CMP;
    case T_EQ:
    case T_NE:
        return C_EQ;
    default:
        return C_END;
    }
}

/**
 * @brief Zpracuje atomický prvek výrazu.
 *
 * Číselný literál, řetězec a jméno se převedou na odpovídající uzel a token
 * se přijme. Prázdné závorky () tvoří literál Unit. Jiný token nastaví chybu 2.
 *
 * @param p Parser.
 * @return Node * Uzel literálu, jména nebo Unit; NULL při chybě.
 */
Node *parse_term(Parser *p) {
    Token t = *peek(p);
    NodeKind kind;
    switch (t.kind) {
    case T_INT:
        kind = N_INTEGER;
        break;
    case T_DOUBLE:
        kind = N_DOUBLE;
        break;
    case T_STRING:
        kind = N_STRING;
        break;
    case T_ID:
        kind = N_NAME;
        break;
    case T_LPAREN:
        // Prázdné závorky () se chápou jako hodnota Unit.
        take(p);
        if (!expect(p, T_RPAREN))
            return NULL;
        return node_new(p->ctx, N_UNIT, t);
    default:
        fail(p->ctx, 2, t.line, t.column, "expected a literal or variable name");
        return NULL;
    }
    // Literál nebo jméno se přijme a vytvoří se z něj uzel.
    take(p);
    return node_new(p->ctx, kind, t);
}

/**
 * @brief Redukuje operátor z vrcholu zásobníku na uzel nad jeho operandy.
 *
 * Unární operátor potřebuje jeden operand, binární dva. Pravý operand je na
 * vrcholu zásobníku hodnot, levý pod ním. Pokud operand chybí, nastaví se chyba 2.
 *
 * @param p Parser.
 * @param s Zásobníky výrazu.
 * @return bool true při úspěchu, false při chybě.
 */
static bool reduce(Parser *p, ExprStack *s) {
    Operator op = s->operators[--s->on];
    bool unary = op.category == C_UNARY;
    // Unární operátor potřebuje jeden operand, binární dva.
    if (s->vn < (unary ? 1u : 2u)) {
        fail(p->ctx, 2, op.token.line, op.token.column, "missing operand");
        return false;
    }
    Node *node = node_new(p->ctx, unary ? N_UNARY : N_BINARY, op.token);
    if (!node)
        return false;
    // Pravý operand je na vrcholu zásobníku hodnot.
    node->right = s->values[--s->vn];
    if (!unary)
        node->left = s->values[--s->vn];
    s->values[s->vn++] = node;
    return true;
}

/**
 * @brief Určuje, zda druh tokenu může ukončit výraz.
 *
 * Ukončovací tokeny jsou konec souboru, konec řádku, DEDENT, středník, čárka,
 * pravá závorka, then a do.
 *
 * @param kind Druh tokenu.
 * @return bool true, pokud token ukončuje výraz.
 */
static bool expression_end(TokenKind kind) {
    // Tokeny, které mohou za výrazem následovat.
    switch (kind) {
        case T_EOF:
        case T_NEWLINE:
        case T_DEDENT:
        case T_SEMI:
        case T_COMMA:
        case T_RPAREN:
        case T_THEN:
        case T_DO:
            return true;
        default:
            return false;
    }
}

/**
 * @brief Zpracuje výraz algoritmem shunting-yard s tabulkou priorit.
 *
 * Operandy se ukládají na zásobník hodnot, operátory na zásobník operátorů.
 * Příchozí operátor se porovná s vrcholem zásobníku podle tabulky priorit:
 * podle výsledku se operátor vloží, nebo se nejdříve redukuje. Podporuje
 * unární plus a minus, závorky a relace, které nelze řetězit (chyba 2).
 * Při konci výrazu musí na zásobníku zůstat jediný uzel. Ve rozšířeném režimu
 * (--extensions) funkce deleguje na parse_extended_expression.
 *
 * @param p Parser.
 * @return Node * Kořen výrazu, nebo NULL při syntaktické chybě.
 */
Node *parse_expression(Parser *p) {
    // Rozšířená syntaxe má vlastní zpracování výrazů.
    if (p->ctx->extensions)
        return parse_extended_expression(p);
    ExprStack s = {0};
    // Příznak, zda se očekává operand (true), nebo binární operátor (false).
    bool operand = true;
    // Počet otevřených závorek.
    size_t groups = 0;
    while (!p->ctx->error) {
        if (!reserve(p, &s))
            return NULL;
        Token t = *peek(p);
        if (operand) {
            // Unární plus a minus se ukládají na zásobník jako C_UNARY.
            if (t.kind == T_PLUS || t.kind == T_MINUS) {
                s.operators[s.on++] = (Operator){*take(p), C_UNARY, 0};
                continue;
            }
            // Otevírací závorka (neprázdná) se uloží na zásobník; zapamatujeme si počet hodnot.
            if (t.kind == T_LPAREN && p->tokens->data[p->pos + 1].kind != T_RPAREN) {
                s.operators[s.on++] = (Operator){*take(p), C_LP, s.vn};
                ++groups;
                continue;
            }
            // Literál nebo jméno se přidá na zásobník hodnot.
            Node *atom = parse_term(p);
            if (!atom)
                return NULL;
            s.values[s.vn++] = atom;
            operand = false;
            continue;
        }
        // Po operandu je očekáván binární operátor nebo ukončení výrazu.
        int incoming = category(t.kind);
        // Neočekávaný token: výraz musí skončit ukončovacím tokenem.
        if (incoming == C_END && !expression_end(t.kind)) {
            fail(p->ctx, 2, t.line, t.column, "expected a binary operator or end of expression");
            return NULL;
        }
        // Konec výrazu uprostřed otevřené závorky je chyba.
        if (incoming == C_END && t.kind != T_RPAREN && groups) {
            fail(p->ctx, 2, t.line, t.column, "expected closing parenthesis");
            return NULL;
        }
        // Operátor na vrcholu zásobníku (C_END, pokud je prázdný).
        int top = s.on ? s.operators[s.on - 1].category : C_END;
        char relation = precedence[top][incoming];
        // Vrcholový operátor má vyšší nebo stejnou prioritu, redukujeme a zkoušíme znovu.
        if (relation == '>') {
            if (!reduce(p, &s))
                return NULL;
            continue;
        }
        // Řetězení porovnání (např. a < b < c) je chyba.
        if (relation == 'x') {
            fail(p->ctx, 2, t.line, t.column, "comparison operators cannot be chained");
            return NULL;
        }
        if (incoming == C_END) {
          // Uzavírací závorka musí uzavírat přesně jeden podvýraz (počet hodnot od otevření + 1).
          if (t.kind == T_RPAREN && groups) {
              if (top != C_LP || s.vn != s.operators[s.on - 1].base + 1) {
                  fail(p->ctx, 2, t.line, t.column, "invalid parenthesized expression");
                  return NULL;
              }
              --s.on;
              --groups;
              take(p);
              continue;
          }
          // Na konci musí zůstat jediný výsledný uzel a žádný operátor.
          if (s.on || s.vn != 1) {
              fail(p->ctx, 2, t.line, t.column, "invalid expression");
              return NULL;
          }
          return s.values[0];
        }
        // Příchozí binární operátor se uloží na zásobník; za ním očekáváme operand.
        s.operators[s.on++] = (Operator){*take(p), incoming, 0};
        operand = true;
    }
    return NULL;
}

/**
 * @brief Zpracuje hodnotu: volání funkce, nebo výraz.
 *
 * Pokud je aktuální token jméno a za ním otevírací závorka, jde o volání.
 * Argumenty jsou výrazy oddělené čárkami; číselný literál může mít znaménko.
 * Koncová čárka je povolena jen tehdy, když je uzavírací závorka na novém
 * řádku. V opačném případě se hodnota zpracuje jako výraz.
 *
 * @param p Parser.
 * @return Node * Uzel volání (N_CALL), nebo kořen výrazu; NULL při chybě.
 */
Node *parse_value(Parser *p) {
    // Rozšířená syntaxe má vlastní zpracování.
    if (p->ctx->extensions)
        return parse_extended_expression(p);
    // Volání je jméno následované otevírací závorkou; jinak jde o výraz.
    if (peek(p)->kind != T_ID || p->tokens->data[p->pos + 1].kind != T_LPAREN)
        return parse_expression(p);
    // Přijmeme jméno funkce a otevírací závorku.
    Token name = *take(p);
    take(p);
    Node *call = node_new(p->ctx, N_CALL, name);
    if (!call)
        return NULL;
    // Prázdný seznam argumentů.
    if (accept(p, T_RPAREN))
        return call;
    while (!p->ctx->error) {
        Node *arg;
        // Argument může mít znaménko, které je povoleno jen u číselného literálu.
        if (peek(p)->kind == T_MINUS || peek(p)->kind == T_PLUS) {
            Token sign = *take(p);
            if (peek(p)->kind != T_INT && peek(p)->kind != T_DOUBLE) {
                fail(p->ctx, 2, sign.line, sign.column, "signed argument must be numeric literal");
                return NULL;
            }
            arg = node_new(p->ctx, N_UNARY, sign);
            Node *number = parse_term(p);
            if (!arg || !number)
                return NULL;
            arg->right = number;
        } else
            arg = parse_term(p);
        if (!arg)
            return NULL;
        // Argument se připojí k uzlu volání.
        node_append(p->ctx, call, arg);
        // Konec seznamu argumentů.
        if (accept(p, T_RPAREN))
            return p->ctx->error ? NULL : call;
        // Mezi argumenty musí být čárka.
        if (!expect(p, T_COMMA))
            return NULL;
        // Koncová čárka je povolena jen tehdy, je-li uzavírací závorka na novém řádku.
        if (peek(p)->kind == T_RPAREN) {
            if (!peek(p)->newline_before) {
                fail(p->ctx, 2, peek(p)->line, peek(p)->column, "trailing comma requires a newline before closing parenthesis");
                return NULL;
            }
            take(p);
            return call;
        }
    }
    return NULL;
}

// Rámec zásobníku pro post-order průchod při určování typu výrazu.
typedef struct {
    Node *node;
    bool visited;
} TypeFrame;

/**
 * @brief Odvodí typ jednoho uzlu z typů jeho potomků.
 *
 * Předpokládá se, že typy potomků jsou již spočítány. Literály mají pevný typ.
 * Jméno se řeší přes callback resolve, neznámé jméno nastaví chybu 3. Aritmetika
 * nad Int a Double dává Double, pokud je alespoň jeden operand Double. Řetězcové
 * sčítání dává String. Relace dávají Boolean a rovnost se navíc povoluje pro dva
 * Unit operandy. Nekompatibilní kombinace nastaví chybu 6.
 *
 * @param ctx Kontext překladu.
 * @param n Uzel, jehož typ se odvozuje.
 * @param resolve Callback pro zjištění typu jména (může být NULL).
 * @param user Uživatelský ukazatel předávaný callbacku resolve.
 * @return Type Odvozený typ uzlu, nebo TYPE_UNKNOWN při chybě.
 */
static Type infer(Context *ctx, Node *n, ResolveType resolve, void *user) {
    // Typy potomků jsou již spočítány (post-order průchod).
    Type a = n->left ? n->left->type : TYPE_UNKNOWN;
    Type b = n->right ? n->right->type : TYPE_UNKNOWN;
    switch (n->kind) {
    case N_INTEGER:
        return TYPE_INT;
    case N_DOUBLE:
        return TYPE_DOUBLE;
    case N_STRING:
        return TYPE_STRING;
    case N_UNIT:
        return TYPE_UNIT;
    case N_NAME:
        // Typ proměnné zjišťuje callback resolve; neznámé jméno je chyba.
        a = resolve ? resolve(user, n) : TYPE_UNKNOWN;
        if (a == TYPE_UNKNOWN)
            fail(ctx, 3, n->token.line, n->token.column, "undefined variable");
        return a;
    case N_UNARY:
        // Unární plus a minus je povoleno jen pro číselný operand; typ se zachová.
        if (b == TYPE_INT || b == TYPE_DOUBLE)
            return b;
        break;
    case N_BINARY: {
        // Číselné typy jsou Int a Double.
        bool numeric = (a == TYPE_INT || a == TYPE_DOUBLE) && (b == TYPE_INT || b == TYPE_DOUBLE);
        TokenKind op = n->token.kind;
        // Řetězcová konkatenace operátorem +.
        if (op == T_PLUS && a == TYPE_STRING && b == TYPE_STRING)
            return TYPE_STRING;
        // Aritmetika: výsledek je Double, pokud je alespoň jeden operand Double, jinak Int.
        if (op == T_PLUS || op == T_MINUS || op == T_STAR || op == T_SLASH) {
            if (numeric)
                return a == TYPE_DOUBLE || b == TYPE_DOUBLE ? TYPE_DOUBLE : TYPE_INT;
        // Porovnání vrací Boolean; rovnost je navíc povolena pro dva Unit operandy.
        } else if (numeric || (a == TYPE_STRING && b == TYPE_STRING) ||
                  ((op == T_EQ || op == T_NE) && a == TYPE_UNIT &&
                    b == TYPE_UNIT)) {
            return TYPE_BOOL;
        }
        break;
    }
    default:
        fail(ctx, 99, n->token.line, n->token.column, "expected an expression AST");
        return TYPE_UNKNOWN;
    }
    // Kombinace typů není povolena.
    fail(ctx, 6, n->token.line, n->token.column,
        "incompatible expression operand types");
    return TYPE_UNKNOWN;
}

/**
 * @brief Určí typ výrazu a nastaví typ všem jeho uzlům.
 *
 * Strom se prochází post-order vlastním zásobníkem, bez rekurze. Zásobník
 * se v případě potřeby zdvojnásobuje a je alokován přes mem_alloc. Pokud
 * condition je true, musí být výraz Boolean (podmínka if/while). Pokud je
 * false, Boolean výraz není povolen. Při chybě vrací TYPE_UNKNOWN.
 *
 * @param ctx Kontext překladu.
 * @param root Kořen výrazu.
 * @param resolve Callback pro zjištění typu jména (může být NULL).
 * @param user Uživatelský ukazatel předávaný callbacku resolve.
 * @param condition true, pokud výraz slouží jako podmínka if/while.
 * @return Type Typ kořene výrazu, nebo TYPE_UNKNOWN při chybě.
 */
Type expression_type(Context *ctx, Node *root, ResolveType resolve, void *user, bool condition) {
    if (!root || ctx->error)
        return TYPE_UNKNOWN;
    // Post-order průchod výrazem pomocí vlastního zásobníku.
    size_t count = 0, capacity = 32;
    TypeFrame *stack = mem_alloc(ctx, capacity * sizeof *stack);
    if (!stack)
        return TYPE_UNKNOWN;
    stack[count++] = (TypeFrame){root, false};
    while (count && !ctx->error) {
        TypeFrame f = stack[--count];
        // Návštěva po zpracování potomků: spočítáme typ uzlu.
        if (f.visited) {
            f.node->type = infer(ctx, f.node, resolve, user);
            continue;
        }
        // Před vložením tří rámců (uzel a jeho dva potomci) zajistíme kapacitu zdvojením.
        if (count + 3 > capacity) {
            if (capacity > SIZE_MAX / 2 / sizeof *stack) {
                fail(ctx, 99, 0, 0, "type stack overflow");
                break;
            }
            capacity *= 2;
            TypeFrame *next = mem_alloc(ctx, capacity * sizeof *next);
            if (!next)
                break;
            memcpy(next, stack, count * sizeof *next);
            stack = next;
        }
        // Uzel se vloží zpět jako navštívený; potomci se vloží pod něj, pravý první,
        // aby se levý zpracoval dříve.
        stack[count++] = (TypeFrame){f.node, true};
        if (f.node->right)
            stack[count++] = (TypeFrame){f.node->right, false};
        if (f.node->left)
            stack[count++] = (TypeFrame){f.node->left, false};
    }
    // Kontrola použití Boolean výrazu: v podmínce musí být Boolean, jinde nesmí být.
    if (!ctx->error && ((condition && root->type != TYPE_BOOL) || (!condition && root->type == TYPE_BOOL)))
        fail(ctx, 6, root->token.line, root->token.column, "Boolean expression is allowed only as an if/while condition");
    return ctx->error ? TYPE_UNKNOWN : root->type;
}
