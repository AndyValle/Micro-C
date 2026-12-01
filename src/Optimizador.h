#ifndef OPTIMIZADOR_H
#define OPTIMIZADOR_H

#include <string>
#include <utility>
#include <vector>

#include "CodigoIntermedio.h"

// ==================================================
// OPTIMIZADOR DE CUADRUPLAS
// ==================================================
// Aplica optimizaciones simples a cada funcion, repitiendolas
// hasta que ya no haya mas cambios:
//
//  1. Plegado de constantes:   2 + 3        ->  5
//  2. Simplificacion algebraica: x + 0, x * 1, x * 0, x / 1
//  3. Propagacion de constantes y copias (dentro de cada bloque)
//  4. Eliminacion de codigo muerto: saltos con condicion constante,
//     codigo inalcanzable, saltos y etiquetas innecesarios, calculos
//     cuyo resultado no se usa y variables que nunca se leen.
//
// Ninguna de ellas cambia lo que hace el programa.
// ==================================================

class Optimizador {

private:

    ProgramaIR& ir;

    // (tecnica, cuantas veces se aplico), en orden de aparicion
    std::vector<std::pair<std::string, int>> contadores;

    void contar(const std::string& tecnica);

    bool plegarConstantes(FuncionIR& f);
    bool propagar(FuncionIR& f);
    bool eliminarCodigoMuerto(FuncionIR& f);
    void quitarLocalesSinUso(FuncionIR& f);

public:

    explicit Optimizador(ProgramaIR& ir);

    void optimizar();

    const std::vector<std::pair<std::string, int>>& estadisticas() const;
};

#endif
