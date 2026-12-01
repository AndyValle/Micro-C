/*
* Programa para probar las optimizaciones
*/
int main( void )
{
 int x, y, z, muerto;
 x = 2 + 3 * 4;      /* se calcula en compilacion */
 y = x * 1 + 0;      /* identidades algebraicas */
 muerto = 99;        /* nunca se lee */
 z = y - x;          /* x y y son constantes conocidas */
 if ( 1 )
   printf( "%d\n", x );
 if ( 0 )
   printf( "esto nunca se imprime\n" );
 while ( 0 ) {
   x = 1;
 }
 printf( "%d\n", z + 10 / 2 );
 return 0;
}
