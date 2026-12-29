#!/bin/sh
# Run once in the extracted folder. Weights download only on user selection.
set -eu
cd "$(dirname "$0")"
python3 -m venv .venv
.venv/bin/python -m pip install --upgrade pip
CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-3} \
CMAKE_ARGS="${CMAKE_ARGS:-} -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DLLAMA_CURL=OFF" \
  .venv/bin/python -m pip install --no-binary=llama-cpp-python -r requirements.txt
.venv/bin/python -c 'import llama_cpp, tokenizers, numpy, vosk'
echo "Bixie is installed. Launch with sh run.sh and choose a model in Bixie."
