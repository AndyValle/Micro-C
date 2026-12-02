#!/usr/bin/env python3
"""
Servidor local del IDE de Micro-C.

Sirve la pagina del editor y, cuando se pulsa "Compilar", ejecuta el
compilador (src/microc) con el codigo escrito y devuelve su salida.
Solo acepta conexiones de esta misma computadora (127.0.0.1).

Uso (desde la carpeta del proyecto):
    python3 ide/servidor.py
    python3 ide/servidor.py --puerto 8001
"""

import argparse
import json
import subprocess
import sys
import tempfile
import threading
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parent
FUENTES = RAIZ / "src"
PRUEBAS = RAIZ / "tests"

# Siempre se piden todas las salidas; la pagina las separa en pestanas
OPCIONES = ["--tokens", "--simbolos", "--cuadruplas", "--optimizar"]

LIMITE_CODIGO = 1_000_000   # bytes
TIEMPO_MAXIMO = 10          # segundos por compilacion

# Unicos archivos estaticos que se sirven
ESTATICOS = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/index.html": ("index.html", "text/html; charset=utf-8"),
    "/utilidades.js": ("utilidades.js", "application/javascript; charset=utf-8"),
}

compilador = FUENTES / "microc"


def reconstruir_si_hace_falta():
    """Compila el compilador si no existe o si cambio algun archivo fuente."""
    cpp = sorted(FUENTES.glob("*.cpp"))

    if not cpp:
        return

    fuentes = cpp + list(FUENTES.glob("*.h"))

    if compilador.exists():
        ultimo_cambio = max(p.stat().st_mtime for p in fuentes)

        if compilador.stat().st_mtime >= ultimo_cambio:
            return

    print("Compilando el compilador de Micro-C...")

    try:
        r = subprocess.run(
            ["g++", "-std=c++17", "-o", str(compilador)] + [str(p) for p in cpp],
            capture_output=True, text=True, encoding="utf-8",
        )
    except FileNotFoundError:
        sys.exit("No se encontro 'g++'. Instala las herramientas de linea de "
                 "comandos (en Mac: xcode-select --install).")

    if r.returncode != 0:
        print(r.stderr)
        sys.exit("El compilador no compilo. Corrige los errores de arriba.")


class Manejador(BaseHTTPRequestHandler):

    def log_message(self, formato, *args):
        pass   # sin ruido en la terminal

    def responder(self, estado, cuerpo, tipo):
        datos = cuerpo if isinstance(cuerpo, bytes) else cuerpo.encode("utf-8")

        self.send_response(estado)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(datos)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(datos)

    def responder_json(self, estado, objeto):
        self.responder(estado, json.dumps(objeto), "application/json; charset=utf-8")

    # ---------------- GET ----------------

    def do_GET(self):
        url = urlparse(self.path)

        if url.path in ESTATICOS:
            nombre, tipo = ESTATICOS[url.path]
            archivo = AQUI / nombre

            if not archivo.is_file():
                return self.responder(404, "No encontrado", "text/plain; charset=utf-8")

            return self.responder(200, archivo.read_bytes(), tipo)

        if url.path == "/api/ejemplos":
            nombres = sorted(p.name for p in PRUEBAS.glob("*.c"))
            return self.responder_json(200, {"ejemplos": nombres})

        if url.path == "/api/ejemplo":
            pedido = parse_qs(url.query).get("nombre", [""])[0]
            archivo = PRUEBAS / Path(pedido).name   # .name evita salir de tests/

            if archivo.suffix == ".c" and archivo.is_file():
                texto = archivo.read_text(encoding="utf-8", errors="replace")
                return self.responder_json(200, {"nombre": archivo.name, "codigo": texto})

            return self.responder_json(404, {"error": "ejemplo no encontrado"})

        self.responder(404, "No encontrado", "text/plain; charset=utf-8")

    # ---------------- POST ----------------

    def do_POST(self):
        if urlparse(self.path).path != "/api/compilar":
            return self.responder(404, "No encontrado", "text/plain; charset=utf-8")

        try:
            largo = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            largo = 0

        if largo <= 0 or largo > LIMITE_CODIGO:
            return self.responder_json(413, {"error": "el codigo esta vacio o es demasiado grande"})

        try:
            codigo = json.loads(self.rfile.read(largo)).get("codigo", "")
        except (ValueError, AttributeError):
            return self.responder_json(400, {"error": "solicitud invalida"})

        if not isinstance(codigo, str):
            return self.responder_json(400, {"error": "solicitud invalida"})

        with tempfile.TemporaryDirectory() as carpeta:
            archivo = Path(carpeta) / "programa.c"
            archivo.write_text(codigo, encoding="utf-8")

            try:
                r = subprocess.run(
                    [str(compilador), str(archivo)] + OPCIONES,
                    capture_output=True, text=True, encoding="utf-8",
                    errors="replace", timeout=TIEMPO_MAXIMO,
                )
            except subprocess.TimeoutExpired:
                return self.responder_json(200, {
                    "ok": False, "salida": "",
                    "errores": "La compilacion tardo demasiado y se cancelo.",
                    "codigo_salida": -1,
                })
            except OSError as e:
                return self.responder_json(500, {"error": "no se pudo ejecutar el compilador: %s" % e})

        self.responder_json(200, {
            "ok": r.returncode == 0,
            "salida": r.stdout,
            "errores": r.stderr,
            "codigo_salida": r.returncode,
        })


def main():
    global compilador

    ap = argparse.ArgumentParser(description="IDE local de Micro-C")
    ap.add_argument("--puerto", type=int, default=8000)
    ap.add_argument("--compilador", help="ruta al ejecutable microc (por defecto src/microc)")
    ap.add_argument("--sin-navegador", action="store_true", help="no abrir el navegador")
    args = ap.parse_args()

    if args.compilador:
        compilador = Path(args.compilador).resolve()
    else:
        reconstruir_si_hace_falta()

    if not compilador.exists():
        sys.exit("No se encontro el compilador en %s" % compilador)

    try:
        servidor = ThreadingHTTPServer(("127.0.0.1", args.puerto), Manejador)
    except OSError:
        sys.exit("El puerto %d esta ocupado. Prueba con: python3 ide/servidor.py "
                 "--puerto %d" % (args.puerto, args.puerto + 1))

    url = "http://127.0.0.1:%d" % args.puerto

    print("IDE de Micro-C listo en %s" % url)
    print("Presiona Ctrl+C para detenerlo.")

    if not args.sin_navegador:
        threading.Timer(0.8, webbrowser.open, [url]).start()

    try:
        servidor.serve_forever()
    except KeyboardInterrupt:
        print("\nIDE detenido.")


if __name__ == "__main__":
    main()
