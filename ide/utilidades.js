// Funciones puras del IDE de Micro-C (no tocan la pagina).
// Se usan desde index.html y se pueden probar con Node.

// Cada encabezado de la salida del compilador es una caja de '=':
//   ==========
//      TITULO
//   ==========
const REGEX_ENCABEZADO = /^={20,}\r?\n[ \t]*(.+?)[ \t]*\r?\n={20,}\r?\n/gm;

// Titulo del compilador -> pestana de la pagina
const PESTANA_DE = {
  'ANALIZADOR LEXICO': 'tokens',
  'ANALIZADOR SINTACTICO': 'ast',
  'ANALIZADOR SEMANTICO': 'semantico',
  'TABLA DE SIMBOLOS': 'simbolos',
  'CODIGO INTERMEDIO': 'cuadruplas',
  'CODIGO INTERMEDIO OPTIMIZADO': 'optimizado',
  'OPTIMIZACIONES': 'optimizado',
};

// Devuelve { clave: texto } con el contenido de cada pestana
function separarSalida(salida) {
  const encabezados = [...salida.matchAll(REGEX_ENCABEZADO)];
  const pestanas = {};

  encabezados.forEach((m, i) => {
    const clave = PESTANA_DE[m[1]];

    if (!clave) return;

    const inicio = m.index + m[0].length;
    const fin = i + 1 < encabezados.length ? encabezados[i + 1].index : salida.length;
    const texto = salida.slice(inicio, fin).replace(/^\s*\n/, '').replace(/\s+$/, '');

    pestanas[clave] = pestanas[clave] ? pestanas[clave] + '\n\n' + texto : texto;
  });

  return pestanas;
}

// "Error sintactico [linea 4, columna 1]: mensaje" -> objeto, o null
function leerError(texto) {
  const m = /Error (\w+) \[linea (\d+), columna (\d+)\]: ([^\n]*)/.exec(texto);

  if (!m) return null;

  return {
    fase: m[1],
    linea: parseInt(m[2], 10),
    columna: parseInt(m[3], 10),
    mensaje: m[4],
  };
}

const FASES = ['Léxico', 'Sintáctico', 'Semántico', 'Código intermedio'];
const INDICE_FASE = { lexico: 0, sintactico: 1, semantico: 2 };

// Estado de cada fase: 'ok', 'error' o 'pendiente'
function estadoFases(ok, error) {
  if (ok) return FASES.map((nombre) => ({ nombre, estado: 'ok' }));

  const fallida = error && error.fase in INDICE_FASE ? INDICE_FASE[error.fase] : -1;

  return FASES.map((nombre, i) => ({
    nombre,
    estado: fallida < 0 ? 'pendiente' : i < fallida ? 'ok' : i === fallida ? 'error' : 'pendiente',
  }));
}

// Posicion en el texto de (linea, columna), ambas desde 1
function posicionEnTexto(texto, linea, columna) {
  const lineas = texto.split('\n');
  const destino = Math.max(1, Math.min(linea, lineas.length));   // linea valida
  let desplazamiento = 0;

  for (let i = 0; i < destino - 1; i++) {
    desplazamiento += lineas[i].length + 1;
  }

  const actual = lineas[destino - 1];

  return desplazamiento + Math.max(0, Math.min(columna - 1, actual.length));
}

if (typeof module !== 'undefined') {
  module.exports = { separarSalida, leerError, estadoFases, posicionEnTexto, FASES };
}
