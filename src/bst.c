// Author: Vladimir Kordonskiy
// Login: x264292

#include "bst.h"
#include <string.h>

/**
 * @brief Vrátí výšku uzlu.
 *
 * Prázdný podstrom má výšku 0.
 *
 * @param node Uzel, jehož výška se zjišťuje.
 * @return int Výška uzlu, nebo 0 pro NULL.
 */
static int height(const BstNode *node) { return node ? node->height : 0; }

/**
 * @brief Vrátí větší ze dvou celých čísel.
 *
 * @param a První číslo.
 * @param b Druhé číslo.
 * @return int Větší z obou čísel.
 */
static int max(int a, int b) { return a > b ? a : b; }

/**
 * @brief Porovná dva řetězce dané délky.
 *
 * Nejdřív se porovnají společné bajty, při shodě rozhoduje délka.
 *
 * @param a Ukazatel na první řetězec.
 * @param an Délka prvního řetězce.
 * @param b Ukazatel na druhý řetězec.
 * @param bn Délka druhého řetězce.
 * @return int -1, pokud a < b; 1, pokud a > b; 0, pokud jsou shodné.
 */
static int compare(const char *a, size_t an, const char *b, size_t bn) {
  // Porovnání společné části obou řetězců
  size_t common = an < bn ? an : bn;
  int order = memcmp(a, b, common);
  if (order)
    return order < 0 ? -1 : 1;
  // Při shodě společné části rozhoduje délka
  return an < bn ? -1 : an > bn ? 1 : 0;
}

/**
 * @brief Přepočítá výšku uzlu podle jeho potomků.
 *
 * @param node Uzel, jehož výška se má aktualizovat.
 */
static void update_height(BstNode *node) {
  node->height = 1 + max(height(node->left), height(node->right));
}

/**
 * @brief Vrátí vyvážení uzlu, tedy rozdíl výšek levého a pravého podstromu.
 *
 * @param node Uzel, jehož vyvážení se počítá.
 * @return int Kladná hodnota znamená těžší levou stranu, záporná pravou.
 */
static int balance(const BstNode *node) {
  return node ? height(node->left) - height(node->right) : 0;
}

/**
 * @brief Provede rotaci doprava kolem uzlu root.
 *
 * @param root Uzel, kolem kterého se rotuje.
 * @return BstNode* Nový kořen podstromu.
 */
static BstNode *rotate_right(BstNode *root) {
  // Levý potomek se stane novým kořenem
  BstNode *pivot = root->left;
  // Pravý podstrom pivotu se přesune na levou stranu původního kořene
  BstNode *middle = pivot->right;
  pivot->right = root;
  root->left = middle;
  // Výšky se přepočítají zdola nahoru
  update_height(root);
  update_height(pivot);
  return pivot;
}

/**
 * @brief Provede rotaci doleva kolem uzlu root.
 *
 * @param root Uzel, kolem kterého se rotuje.
 * @return BstNode* Nový kořen podstromu.
 */
static BstNode *rotate_left(BstNode *root) {
  // Pravý potomek se stane novým kořenem
  BstNode *pivot = root->right;
  // Levý podstrom pivotu se přesune na pravou stranu původního kořene
  BstNode *middle = pivot->left;
  pivot->left = root;
  root->right = middle;
  // Výšky se přepočítají zdola nahoru
  update_height(root);
  update_height(pivot);
  return pivot;
}

/**
 * @brief Vyhledá hodnotu podle klíče iterativně.
 *
 * @param root Kořen stromu.
 * @param key Hledaný klíč.
 * @param length Délka klíče.
 * @return void* Nalezená hodnota, nebo NULL.
 */
void *bst_find(const BstNode *root, const char *key, size_t length) {
  while (root) {
    int order = compare(key, length, root->key, root->length);
    // Klíč nalezen, vrátíme jeho hodnotu
    if (!order)
      return root->value;
    // Podle porovnání pokračujeme doleva nebo doprava
    root = order < 0 ? root->left : root->right;
  }
  return NULL;
}

/**
 * @brief Rekurzivně vloží klíč do podstromu a vyváží jej.
 *
 * @param ctx Kontext překladu.
 * @param root Kořen podstromu.
 * @param key Vkládaný klíč.
 * @param length Délka klíče.
 * @param value Hodnota, která se má uložit.
 * @param inserted Výstup: nastaví se na true, pokud se klíč vložil.
 * @return BstNode* Nový kořen podstromu.
 */
static BstNode *insert_node(Context *ctx, BstNode *root, const char *key,
                            size_t length, void *value, bool *inserted) {
  // Prázdné místo, vytvoříme nový list
  if (!root) {
    BstNode *node = mem_alloc(ctx, sizeof *node);
    if (!node)
      return NULL;
    node->key = key;
    node->length = length;
    node->value = value;
    node->height = 1;
    *inserted = true;
    return node;
  }

  // Klíč již existuje, strom zůstává beze změny
  int order = compare(key, length, root->key, root->length);
  if (!order)
    return root;
  // Rekurzivní vložení do správné poloviny stromu
  if (order < 0)
    root->left = insert_node(ctx, root->left, key, length, value, inserted);
  else
    root->right = insert_node(ctx, root->right, key, length, value, inserted);
  if (ctx->error)
    return root;

  // Přepočet výšky a kontrola vyvážení po vložení
  update_height(root);
  int factor = balance(root);
  // Levá strana je těžší: rozlišíme případ LL a LR
  if (factor > 1) {
    if (compare(key, length, root->left->key, root->left->length) > 0)
      root->left = rotate_left(root->left);
    return rotate_right(root);
  }
  // Pravá strana je těžší: rozlišíme případ RR a RL
  if (factor < -1) {
    if (compare(key, length, root->right->key, root->right->length) < 0)
      root->right = rotate_right(root->right);
    return rotate_left(root);
  }
  return root;
}

/**
 * @brief Veřejné rozhraní pro vložení klíče do stromu.
 *
 * @param ctx Kontext překladu.
 * @param root Dvojitý ukazatel na kořen stromu.
 * @param key Vkládaný klíč.
 * @param length Délka klíče.
 * @param value Hodnota, která se má uložit.
 * @param inserted Výstup: true, pokud byl klíč vložen.
 * @return bool true, pokud operace neskončila chybou.
 */
bool bst_insert(Context *ctx, BstNode **root, const char *key, size_t length,
                void *value, bool *inserted) {
  // Výchozí hodnota výstupního příznaku
  if (inserted)
    *inserted = false;
  // Kontrola platnosti vstupních parametrů a stavu kontextu
  if (!ctx || !root || !key || !inserted || ctx->error)
    return false;
  *root = insert_node(ctx, *root, key, length, value, inserted);
  return !ctx->error;
}

/**
 * @brief Najde uzel s nejmenším klíčem v podstromu.
 *
 * @param root Kořen podstromu.
 * @return BstNode* Uzel s nejmenším klíčem, nebo NULL pro prázdný strom.
 */
static BstNode *minimum(BstNode *root) {
  // Nejmenší klíč je vždy nejvíce vlevo
  while (root && root->left)
    root = root->left;
  return root;
}

/**
 * @brief Přepočítá výšku a znovu vyváží uzel po odstranění klíče.
 *
 * @param root Uzel, který se má vyvážit.
 * @return BstNode* Nový kořen podstromu.
 */
static BstNode *rebalance(BstNode *root) {
  if (!root)
    return NULL;
  update_height(root);
  int factor = balance(root);
  // Levá strana je těžší: případ LL nebo LR
  if (factor > 1) {
    if (balance(root->left) < 0)
      root->left = rotate_left(root->left);
    return rotate_right(root);
  }
  // Pravá strana je těžší: případ RR nebo RL
  if (factor < -1) {
    if (balance(root->right) > 0)
      root->right = rotate_right(root->right);
    return rotate_left(root);
  }
  return root;
}

/**
 * @brief Rekurzivně odstraní klíč z podstromu.
 *
 * Uzel se dvěma potomky se nahradí svým následníkem (nejmenším prvkem
 * pravého podstromu).
 *
 * @param root Kořen podstromu.
 * @param key Klíč, který se má odstranit.
 * @param length Délka klíče.
 * @param removed Výstup: true, pokud byl klíč nalezen a odstraněn.
 * @return BstNode* Nový kořen podstromu.
 */
static BstNode *remove_node(BstNode *root, const char *key, size_t length,
                            bool *removed) {
  if (!root)
    return NULL;
  int order = compare(key, length, root->key, root->length);
  // Hledání pokračuje v levém nebo pravém podstromu
  if (order < 0)
    root->left = remove_node(root->left, key, length, removed);
  else if (order > 0)
    root->right = remove_node(root->right, key, length, removed);
  else {
    // Nalezený uzel
    *removed = true;
    // Uzel s nejvýše jedním potomkem lze nahradit přímo tímto potomkem
    if (!root->left)
      return root->right;
    if (!root->right)
      return root->left;
    // Uzel se dvěma potomky: převezmeme klíč a hodnotu jeho následníka
    BstNode *next = minimum(root->right);
    root->key = next->key;
    root->length = next->length;
    root->value = next->value;
    // Následníka odstraníme z pravého podstromu
    bool successor_removed = false;
    root->right = remove_node(root->right, next->key, next->length,
                               &successor_removed);
  }
  return rebalance(root);
}

/**
 * @brief Veřejné rozhraní pro odstranění klíče ze stromu.
 *
 * @param root Dvojitý ukazatel na kořen stromu.
 * @param key Klíč, který se má odstranit.
 * @param length Délka klíče.
 * @return bool true, pokud byl klíč odstraněn.
 */
bool bst_remove(BstNode **root, const char *key, size_t length) {
  if (!root || !key)
    return false;
  bool removed = false;
  *root = remove_node(*root, key, length, &removed);
  return removed;
}
