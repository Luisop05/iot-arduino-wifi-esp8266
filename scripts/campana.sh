#!/bin/sh
# Tres repeticiones de la prueba de conectividad IP (cada una 150 s reales)
cd "$(dirname "$0")/.."
for k in 1 2 3; do
  python3 scripts/prueba_ip.py datos/rep$k --dur 150
done
