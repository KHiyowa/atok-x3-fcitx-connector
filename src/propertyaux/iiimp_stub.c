/* PropertyAux only needs the libiiimp.so.1 dependency to resolve. The ABI
 * reconstruction found no imported libiiimp symbols in PropertyAux. */
int propertyaux_iiimp_soname_stub(void) { return 0; }
