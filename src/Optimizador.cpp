#include "Optimizador.h"

#include <unordered_map>
#include <unordered_set>
#include <utility>

// ==================================================
// UTILIDADES
// ==================================================

namespace {

bool esAritmetica(OpIR op)
{
    return op == OpIR::ADD || op == OpIR::SUB ||
           op == OpIR::MUL || op == OpIR::DIV;
}

bool esComparacion(OpIR op)
{
    return op == OpIR::LT || op == OpIR::LE || op == OpIR::GT ||
           op == OpIR::GE || op == OpIR::EQ || op == OpIR::NE;
}

bool esConstante(const Operando& o)
{
    return o.clase == Operando::Clase::CONSTANTE;
}

bool esConstante(const Operando& o, int valor)
{
    return esConstante(o) && o.valor == valor;
}

// Variables o temporales: lo que puede tener un valor conocido
bool esVariable(const Operando& o)
{
    return o.clase == Operando::Clase::LOCAL ||
           o.clase == Operando::Clase::GLOBAL ||
           o.clase == Operando::Clase::TEMPORAL;
}

std::string clave(const Operando& o)
{
    switch (o.clase)
    {
        case Operando::Clase::LOCAL:  return "L:" + o.nombre;
        case Operando::Clase::GLOBAL: return "G:" + o.nombre;
        default:                      return "T:" + o.nombre;
    }
}

Cuadrupla asignar(const Operando& valor, const Operando& destino)
{
    return { OpIR::ASSIGN, valor, Operando::ninguno(), destino };
}

// Una cuadrupla es "pura" si no tiene efectos fuera de su resultado,
// asi que se puede borrar cuando nadie usa ese resultado.
// La division solo es pura si no puede dividir entre cero.

bool esPura(const Cuadrupla& q)
{
    if (q.op == OpIR::DIV)
    {
        return esConstante(q.arg2) && q.arg2.valor != 0;
    }

    return esAritmetica(q.op) || esComparacion(q.op) ||
           q.op == OpIR::NEG || q.op == OpIR::ASSIGN;
}

std::unordered_set<std::string> etiquetasReferenciadas(const std::vector<Cuadrupla>& c)
{
    std::unordered_set<std::string> destinos;

    for (const Cuadrupla& q : c)
    {
        if (q.op == OpIR::JUMP || q.op == OpIR::JUMPF)
        {
            destinos.insert(q.resultado.nombre);
        }
    }

    return destinos;
}

void borrar(std::vector<Cuadrupla>& codigo, const std::vector<bool>& marcas)
{
    std::vector<Cuadrupla> nuevo;

    for (size_t i = 0; i < codigo.size(); i++)
    {
        if (!marcas[i])
        {
            nuevo.push_back(codigo[i]);
        }
    }

    codigo = std::move(nuevo);
}

bool alguno(const std::vector<bool>& marcas)
{
    for (bool m : marcas)
    {
        if (m) return true;
    }

    return false;
}

}  // namespace


Optimizador::Optimizador(ProgramaIR& ir) : ir(ir) {}


void Optimizador::contar(const std::string& tecnica)
{
    for (auto& par : contadores)
    {
        if (par.first == tecnica)
        {
            par.second++;
            return;
        }
    }

    contadores.push_back({ tecnica, 1 });
}


const std::vector<std::pair<std::string, int>>& Optimizador::estadisticas() const
{
    return contadores;
}


// ==================================================
// PROGRAMA
// ==================================================

void Optimizador::optimizar()
{
    for (FuncionIR& f : ir.funciones)
    {
        // Cada optimizacion puede habilitar a las demas, asi que se
        // repite hasta que ninguna cambie nada.
        for (int ronda = 0; ronda < 50; ronda++)
        {
            bool cambio = false;

            cambio |= plegarConstantes(f);
            cambio |= propagar(f);
            cambio |= eliminarCodigoMuerto(f);

            if (!cambio)
            {
                break;
            }
        }

        quitarLocalesSinUso(f);
    }
}


// ==================================================
// 1 y 2. PLEGADO DE CONSTANTES Y SIMPLIFICACION ALGEBRAICA
//
//   t1 = 2 + 3        ->   t1 = 5
//   t2 = x + 0        ->   t2 = x
//   t3 = x * 0        ->   t3 = 0
// ==================================================

bool Optimizador::plegarConstantes(FuncionIR& f)
{
    bool cambio = false;

    for (Cuadrupla& q : f.codigo)
    {
        if (q.op == OpIR::NEG)
        {
            if (esConstante(q.arg1))
            {
                q = asignar(Operando::constante(-q.arg1.valor), q.resultado);
                contar("Plegado de constantes");
                cambio = true;
            }

            continue;
        }

        if (!esAritmetica(q.op) && !esComparacion(q.op))
        {
            continue;
        }

        const Operando a = q.arg1;
        const Operando b = q.arg2;

        // Las dos entradas son constantes: se calcula en compilacion
        if (esConstante(a) && esConstante(b))
        {
            int x = a.valor;
            int y = b.valor;
            int r = 0;
            bool posible = true;

            switch (q.op)
            {
                case OpIR::ADD: r = static_cast<int>(static_cast<unsigned>(x) + static_cast<unsigned>(y)); break;
                case OpIR::SUB: r = static_cast<int>(static_cast<unsigned>(x) - static_cast<unsigned>(y)); break;
                case OpIR::MUL: r = static_cast<int>(static_cast<unsigned>(x) * static_cast<unsigned>(y)); break;
                case OpIR::DIV: if (y == 0) posible = false; else r = x / y; break;
                case OpIR::LT:  r = x < y;  break;
                case OpIR::LE:  r = x <= y; break;
                case OpIR::GT:  r = x > y;  break;
                case OpIR::GE:  r = x >= y; break;
                case OpIR::EQ:  r = x == y; break;
                case OpIR::NE:  r = x != y; break;
                default: posible = false; break;
            }

            // Una division entre cero constante se deja: fallara al ejecutarse
            if (posible)
            {
                q = asignar(Operando::constante(r), q.resultado);
                contar("Plegado de constantes");
                cambio = true;
            }

            continue;
        }

        // Una sola constante: identidades algebraicas
        bool simplificada = true;

        switch (q.op)
        {
            case OpIR::ADD:
                if (esConstante(b, 0))      q = asignar(a, q.resultado);
                else if (esConstante(a, 0)) q = asignar(b, q.resultado);
                else simplificada = false;
                break;

            case OpIR::SUB:
                if (esConstante(b, 0))      q = asignar(a, q.resultado);
                else simplificada = false;
                break;

            case OpIR::MUL:
                if (esConstante(b, 1))      q = asignar(a, q.resultado);
                else if (esConstante(a, 1)) q = asignar(b, q.resultado);
                else if (esConstante(a, 0) || esConstante(b, 0))
                    q = asignar(Operando::constante(0), q.resultado);
                else simplificada = false;
                break;

            case OpIR::DIV:
                if (esConstante(b, 1))      q = asignar(a, q.resultado);
                else simplificada = false;
                break;

            default:
                simplificada = false;
                break;
        }

        if (simplificada)
        {
            contar("Simplificacion algebraica");
            cambio = true;
        }
    }

    return cambio;
}


// ==================================================
// 3. PROPAGACION DE CONSTANTES Y COPIAS
//
//   x = 5            x = 5
//   y = x + 3   ->   y = 5 + 3     (y luego se pliega a 8)
//
// Se hace en cada bloque basico: al llegar a una etiqueta se
// olvida todo lo conocido (alli confluyen varios caminos), y una
// llamada olvida las variables globales (la funcion puede cambiarlas).
// ==================================================

bool Optimizador::propagar(FuncionIR& f)
{
    bool cambio = false;

    std::unordered_map<std::string, Operando> conocido;

    // 'v' acaba de recibir un valor nuevo: lo que se sabia de ella,
    // y lo que dependia de ella, deja de ser valido
    auto olvidar = [&](const Operando& v)
    {
        std::string k = clave(v);

        conocido.erase(k);

        for (auto it = conocido.begin(); it != conocido.end();)
        {
            if (esVariable(it->second) && clave(it->second) == k)
            {
                it = conocido.erase(it);
            }
            else
            {
                ++it;
            }
        }
    };

    auto sustituir = [&](Operando& o)
    {
        if (!esVariable(o))
        {
            return;
        }

        auto it = conocido.find(clave(o));

        if (it != conocido.end())
        {
            o = it->second;
            cambio = true;
            contar("Propagacion de constantes y copias");
        }
    };

    for (Cuadrupla& q : f.codigo)
    {
        if (q.op == OpIR::LABEL)
        {
            conocido.clear();
            continue;
        }

        // Las lecturas usan los valores conocidos
        switch (q.op)
        {
            case OpIR::ADD: case OpIR::SUB: case OpIR::MUL: case OpIR::DIV:
            case OpIR::LT:  case OpIR::LE:  case OpIR::GT:  case OpIR::GE:
            case OpIR::EQ:  case OpIR::NE:
                sustituir(q.arg1);
                sustituir(q.arg2);
                break;

            case OpIR::NEG: case OpIR::ASSIGN: case OpIR::JUMPF:
            case OpIR::PARAM: case OpIR::RETURN:
                sustituir(q.arg1);
                break;

            default:
                break;
        }

        // Las escrituras actualizan lo que se sabe
        switch (q.op)
        {
            case OpIR::ASSIGN:
                olvidar(q.resultado);

                if (esConstante(q.arg1) ||
                    ((q.arg1.clase == Operando::Clase::LOCAL ||
                      q.arg1.clase == Operando::Clase::GLOBAL) &&
                     clave(q.arg1) != clave(q.resultado)))
                {
                    conocido[clave(q.resultado)] = q.arg1;
                }

                break;

            case OpIR::CALL:
                for (auto it = conocido.begin(); it != conocido.end();)
                {
                    bool usaGlobal =
                        it->first.rfind("G:", 0) == 0 ||
                        (it->second.clase == Operando::Clase::GLOBAL);

                    it = usaGlobal ? conocido.erase(it) : std::next(it);
                }

                if (!q.resultado.vacio())
                {
                    olvidar(q.resultado);
                }

                break;

            case OpIR::ADD: case OpIR::SUB: case OpIR::MUL: case OpIR::DIV:
            case OpIR::LT:  case OpIR::LE:  case OpIR::GT:  case OpIR::GE:
            case OpIR::EQ:  case OpIR::NE:  case OpIR::NEG:
                olvidar(q.resultado);
                break;

            default:
                break;
        }
    }

    return cambio;
}


// ==================================================
// 4. ELIMINACION DE CODIGO MUERTO
// ==================================================

bool Optimizador::eliminarCodigoMuerto(FuncionIR& f)
{
    bool cambio = false;

    std::vector<Cuadrupla>& c = f.codigo;

    // a) JUMPF con condicion constante: o nunca salta o siempre salta
    {
        std::vector<bool> marcas(c.size(), false);

        for (size_t i = 0; i < c.size(); i++)
        {
            if (c[i].op == OpIR::JUMPF && esConstante(c[i].arg1))
            {
                if (c[i].arg1.valor != 0)
                {
                    marcas[i] = true;   // la condicion se cumple: no salta nunca
                }
                else
                {
                    c[i] = { OpIR::JUMP, Operando::ninguno(),
                             Operando::ninguno(), c[i].resultado };
                }

                contar("Saltos con condicion constante");
                cambio = true;
            }
        }

        borrar(c, marcas);
    }

    // b) Codigo inalcanzable: lo que sigue a un JUMP o RETURN hasta
    //    una etiqueta a la que alguien salte
    {
        std::unordered_set<std::string> referenciadas = etiquetasReferenciadas(c);
        std::vector<bool> marcas(c.size(), false);
        bool alcanzable = true;

        for (size_t i = 0; i < c.size(); i++)
        {
            if (c[i].op == OpIR::LABEL)
            {
                if (referenciadas.count(c[i].resultado.nombre) > 0)
                {
                    alcanzable = true;
                }

                continue;
            }

            if (!alcanzable)
            {
                marcas[i] = true;
                contar("Codigo inalcanzable");
                cambio = true;
                continue;
            }

            if (c[i].op == OpIR::JUMP || c[i].op == OpIR::RETURN)
            {
                alcanzable = false;
            }
        }

        borrar(c, marcas);
    }

    // c) Salto a la etiqueta que viene justo despues
    {
        std::vector<bool> marcas(c.size(), false);

        for (size_t i = 0; i < c.size(); i++)
        {
            if (c[i].op != OpIR::JUMP)
            {
                continue;
            }

            for (size_t j = i + 1; j < c.size() && c[j].op == OpIR::LABEL; j++)
            {
                if (c[j].resultado.nombre == c[i].resultado.nombre)
                {
                    marcas[i] = true;
                    contar("Saltos redundantes");
                    cambio = true;
                    break;
                }
            }
        }

        borrar(c, marcas);
    }

    // d) Etiquetas a las que nadie salta
    {
        std::unordered_set<std::string> referenciadas = etiquetasReferenciadas(c);
        std::vector<bool> marcas(c.size(), false);

        for (size_t i = 0; i < c.size(); i++)
        {
            if (c[i].op == OpIR::LABEL &&
                referenciadas.count(c[i].resultado.nombre) == 0)
            {
                marcas[i] = true;
                contar("Etiquetas sin uso");
                cambio = true;
            }
        }

        borrar(c, marcas);
    }

    // e) Calculos cuyo temporal no se usa nunca. Al borrar uno pueden
    //    quedar sin uso los temporales que lo alimentaban, por eso se repite.
    for (bool seguir = true; seguir;)
    {
        seguir = false;

        std::unordered_map<std::string, int> usos;

        for (const Cuadrupla& q : c)
        {
            if (q.arg1.clase == Operando::Clase::TEMPORAL) usos[q.arg1.nombre]++;
            if (q.arg2.clase == Operando::Clase::TEMPORAL) usos[q.arg2.nombre]++;
        }

        std::vector<bool> marcas(c.size(), false);

        for (size_t i = 0; i < c.size(); i++)
        {
            if (c[i].resultado.clase == Operando::Clase::TEMPORAL &&
                esPura(c[i]) && usos[c[i].resultado.nombre] == 0)
            {
                marcas[i] = true;
                contar("Calculos sin uso");
            }
        }

        if (alguno(marcas))
        {
            borrar(c, marcas);
            seguir = true;
            cambio = true;
        }
    }

    // f) Asignaciones a variables locales que nunca se leen
    {
        std::unordered_set<std::string> leidas;

        for (const Cuadrupla& q : c)
        {
            if (q.arg1.clase == Operando::Clase::LOCAL) leidas.insert(q.arg1.nombre);
            if (q.arg2.clase == Operando::Clase::LOCAL) leidas.insert(q.arg2.nombre);
        }

        std::vector<bool> marcas(c.size(), false);

        for (size_t i = 0; i < c.size(); i++)
        {
            if (c[i].op == OpIR::ASSIGN &&
                c[i].resultado.clase == Operando::Clase::LOCAL &&
                leidas.count(c[i].resultado.nombre) == 0)
            {
                marcas[i] = true;
                contar("Asignaciones a variables nunca leidas");
                cambio = true;
            }
        }

        borrar(c, marcas);
    }

    return cambio;
}


// Las variables locales que ya no aparecen en ninguna cuadrupla
// no necesitan espacio en el marco de la funcion

void Optimizador::quitarLocalesSinUso(FuncionIR& f)
{
    std::unordered_set<std::string> usadas;

    for (const Cuadrupla& q : f.codigo)
    {
        for (const Operando* o : { &q.arg1, &q.arg2, &q.resultado })
        {
            if (o->clase == Operando::Clase::LOCAL)
            {
                usadas.insert(o->nombre);
            }
        }
    }

    std::vector<VariableIR> conservadas;

    for (const VariableIR& v : f.locales)
    {
        if (usadas.count(v.nombre) > 0)
        {
            conservadas.push_back(v);
        }
        else
        {
            contar("Variables locales eliminadas");
        }
    }

    f.locales = std::move(conservadas);
}
