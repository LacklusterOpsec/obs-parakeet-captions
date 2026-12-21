# Spec Delta

## Purpose

Keep each GPU runtime backend as a separately verified, self-contained package
so CUDA and Vulkan files are never mixed.

## ADDED Requirements

### Requirement: Runtime variants are packaged separately and verified

The release process SHALL build and package each GPU runtime variant as its own
zip (CUDA 12.9, CUDA 13.5, Vulkan), SHALL verify the variant's backend before
zipping, and SHALL NOT mix CUDA and Vulkan backend DLLs in one package.

#### Scenario: CUDA variant packaging
- **WHEN** a CUDA runtime variant is packaged
- **THEN** its `pkc_ggml-cuda.dll` fatbin is checked against the portable
  architecture list and the package carries that variant's CUDA runtime DLLs

#### Scenario: Vulkan variant packaging
- **WHEN** the Vulkan runtime variant is packaged
- **THEN** the runtime contains `pkc_ggml-vulkan.dll` and no CUDA runtime/backend
  DLLs, relies on the system Vulkan loader (`vulkan-1.dll`), and the package
  includes `LICENSE`, `THIRD_PARTY_NOTICES.md` and the license texts
