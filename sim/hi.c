#include <avr/io.h>
int main(){ const char*s="hello\n"; while(*s) GPIOR0=*s++; asm volatile("cli"); asm volatile("sleep"); }
