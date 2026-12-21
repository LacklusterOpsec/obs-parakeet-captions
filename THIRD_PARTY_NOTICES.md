# Third-party notices

`obs-parakeet-captions` is licensed under the GNU General Public License v2.0
(see `LICENSE`). The packages also redistribute the components listed below.
Each component remains under its own license terms; nothing here changes those
terms.

## parakeet.cpp

The bundled `parakeet.dll` is built from
[parakeet.cpp](https://github.com/mudler/parakeet.cpp) at commit
`01abde80dd018570f7590bf59fcb46a495e8c0c2`, with shared-library names renamed
`pkc_ggml*.dll`.

```
MIT License

Copyright (c) 2026 the parakeet.cpp authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ggml

The bundled `pkc_ggml*.dll` libraries are built from
[ggml](https://github.com/ggml-org/ggml) as vendored in parakeet.cpp.

```
MIT License

Copyright (c) 2023-2026 The ggml authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ced.cpp and voice-detect.cpp

These optional parakeet.cpp components are compiled into the bundled runtime.

```
MIT License

Copyright (c) 2026 the ced.cpp authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

```
MIT License

Copyright (c) 2026 the voice-detect.cpp authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## dr_wav

parakeet.cpp uses [dr_wav](https://github.com/mackron/dr_libs) by David Reid,
dual-licensed under the Unlicense (public domain) or MIT No Attribution
(MIT-0). See the license statement at the end of `dr_wav.h` in the pinned
parakeet.cpp source.

## Vulkan backend (Vulkan variant only)

The `vulkan` runtime variant (`pkc_ggml-vulkan.dll`) is built with ggml's
Vulkan backend against the Khronos Vulkan headers and import library from the
LunarG Vulkan SDK. It loads the system-installed Vulkan loader
(`vulkan-1.dll`), which is not bundled in this package. Vulkan is a trademark
of the Khronos Group Inc.

## NVIDIA CUDA Toolkit libraries

The packages include unmodified NVIDIA redistributable runtime files:

- CUDA 12.9 variant (`cuda12.9`): `cublas64_12.dll`, `cublasLt64_12.dll`,
  `cudart64_12.dll`
- CUDA 13.5 variant (`cuda13.5`): `cublas64_13.dll`, `cublasLt64_13.dll`,
  `cudart64_13.dll`

These files are redistributed under the **NVIDIA Software License Agreement
and CUDA Supplement** (CUDA Toolkit EULA, last updated January 26, 2026),
Section 2.6 Attachment A (CUDA Runtime and CUDA BLAS Library entries, including
version-numbered file names). They are not open-source software and are not
modified by this project.

- NVIDIA CUDA Toolkit EULA:
  <https://docs.nvidia.com/cuda/eula/index.html>
- Copies of the applicable EULA shipped with this package:
  `licenses/NVIDIA-CUDA-12.9-EULA.txt` and
  `licenses/NVIDIA-CUDA-13.5-EULA.txt`

NVIDIA, CUDA, cuBLAS and related marks are trademarks of NVIDIA Corporation.
This project is not affiliated with or endorsed by NVIDIA.

## Microsoft Visual C++ runtime

`vcomp140.dll` is the Microsoft Visual C++ OpenMP runtime redistributable.
It is unmodified and is redistributed under the Microsoft Visual Studio
license terms for redistributable code. Microsoft is the sole licensor of
this file; this project is not affiliated with or endorsed by Microsoft.

- Visual C++ redistribution guidance and license terms:
  <https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist>

## Models (not included in the packages)

No model weights are included in the plugin packages. Models are downloaded
from [`mudler/parakeet-cpp-gguf`](https://huggingface.co/mudler/parakeet-cpp-gguf)
only when the user selects one, and each model file keeps its own license and
attribution terms from its model card and repository. Model families in the
catalogue include:

- `realtime_eou_*`: NVIDIA Open Model License
- `nemotron-*`: OpenMDW-1.1 (NVIDIA)
- `tdt-*`, `ctc-*`, `rnnt-*`, `tdt_ctc-*`: CC-BY-4.0 (NVIDIA)
- `ultra-*`, `redux-*`: CC-BY-4.0 (Moondream, NVIDIA)
- `phonon-*`: CC-BY-4.0 (Fermion Research, NVIDIA)
- `silero-vad-*`: MIT (Silero Team)
- `parakeet-bundle-*`: mixed; one license per component, listed in the
  repository's component/license information

See the repository's `README.md` for the licence table and links, the model
cards at <https://huggingface.co/mudler/parakeet-cpp-gguf>, and upstream
parakeet.cpp's model/licence documentation for full attribution and licence
links. CC-BY-4.0 material requires attribution per the
[Creative Commons Attribution 4.0 license](https://creativecommons.org/licenses/by/4.0/).

## OBS Studio, Qt and platform libraries

The plugin links at runtime to OBS Studio, `obs-frontend-api`, Qt and Windows
system libraries provided by the user's OBS installation and operating
system. Those libraries are **not** bundled in the plugin packages and remain
under their own licenses.
