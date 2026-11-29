// Author: Vladimir Kordonskiy
// Login: x264292

#ifndef IFJ26_BST_H
#define IFJ26_BST_H

#include "utils.h"

/**
 * @brief Uzel samovyvažovacího binárního vyhledávacího stromu (AVL).
 *
 * Klíč je zadán jako dvojice ukazatel a délka, takže nemusí být
 * ukončen nulovým bajtem.
 */
typedef struct BstNode {
  const char *key;         // Ukazatel na klíč
  size_t length;           // Délka klíče v bajtech
  void *value;             // Hodnota uložená pod klíčem
  int height;              // Výška podstromu, potřebná pro vyvažování
  struct BstNode *left, *right;  // Levý a pravý potomek
} BstNode;

/**
 * @brief Vyhledá hodnotu podle klíče.
 *
 * @param root Kořen stromu.
 * @param key Hledaný klíč.
 * @param length Délka klíče.
 * @return void* Nalezená hodnota, nebo NULL, pokud klíč neexistuje.
 */
void *bst_find(const BstNode *root, const char *key, size_t length);

/**
 * @brief Vloží nový klíč a hodnotu do stromu.
 *
 * Pokud klíč ve stromu už existuje, strom se nemění.
 *
 * @param ctx Kontext překladu.
 * @param root Dvojitý ukazatel na kořen stromu, který se může změnit.
 * @param key Vkládaný klíč.
 * @param length Délka klíče.
 * @param value Hodnota, která se má uložit.
 * @param inserted Výstup: true, pokud byl klíč skutečně vložen.
 * @return bool true, pokud operace neskončila chybou.
 */
bool bst_insert(Context *ctx, BstNode **root, const char *key, size_t length, void *value, bool *inserted);

/**
 * @brief Odstraní klíč ze stromu.
 *
 * @param root Dvojitý ukazatel na kořen stromu, který se může změnit.
 * @param key Klíč, který se má odstranit.
 * @param length Délka klíče.
 * @return bool true, pokud byl klíč nalezen a odstraněn.
 */
bool bst_remove(BstNode **root, const char *key, size_t length);

#endif
