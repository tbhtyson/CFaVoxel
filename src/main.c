/* Minimal SDL_GPU compute + graphics, written to be read top-to-bottom.
 * Compute writes a color into a tiny buffer; a fullscreen triangle reads it.
 * Shaders: GLSL -> glslc -> SPIR-V -> SDL_shadercross -> backend. */
#include "SDL3/SDL_video.h"
#include "color.comp.h" /* defines color_comp_spv[] */
#include "tri.frag.h"   /* defines tri_frag_spv[]   */
#include "tri.vert.h"   /* defines tri_vert_spv[]   */
#include <SDL3/SDL.h>
#include <SDL3_shadercross/SDL_shadercross.h>
#include <stdio.h>
#include <stdlib.h>

/* SPIR-V is just bytes; read a whole file into memory. */

int main(void) {
  /* 1. Bring up SDL, shadercross, a window, and a GPU device. ------------ */
  SDL_Init(SDL_INIT_VIDEO);
  SDL_ShaderCross_Init(); /* load the shader-cross helpers */

  SDL_Window *window =
      SDL_CreateWindow("compute -> graphics", 320, 240, SDL_WINDOW_RESIZABLE);

  /* Ask shadercross which formats it can emit from SPIR-V, then let SDL
   * pick a backend supporting one of them (Vulkan on Linux). */
  SDL_GPUShaderFormat fmts = SDL_ShaderCross_GetSPIRVShaderFormats();
  SDL_GPUDevice *dev = SDL_CreateGPUDevice(fmts, /*debug=*/true, NULL);
  SDL_ClaimWindowForGPUDevice(dev, window); /* attach a swapchain to window */

  /* 2. Load SPIR-V and compile shaders / pipelines through shadercross. -- */

  /* The bytes are already in .rodata: nothing to read from disk, nothing to
   * free. sizeof gives the byte count of the array. */
  SDL_ShaderCross_SPIRV_Info vi = {.bytecode = (const Uint8 *)tri_vert_spv,
                                   .bytecode_size = sizeof tri_vert_spv,
                                   .entrypoint = "main",
                                   .shader_stage =
                                       SDL_SHADERCROSS_SHADERSTAGE_VERTEX};
  SDL_ShaderCross_SPIRV_Info fi = {.bytecode = (const Uint8 *)tri_frag_spv,
                                   .bytecode_size = sizeof tri_frag_spv,
                                   .entrypoint = "main",
                                   .shader_stage =
                                       SDL_SHADERCROSS_SHADERSTAGE_FRAGMENT};
  SDL_ShaderCross_SPIRV_Info ci = {.bytecode = (const Uint8 *)color_comp_spv,
                                   .bytecode_size = sizeof color_comp_spv,
                                   .entrypoint = "main",
                                   .shader_stage =
                                       SDL_SHADERCROSS_SHADERSTAGE_COMPUTE};

  /* resource counts + CompileGraphicsShaderFromSPIRV x2 +
   * CompileComputePipelineFromSPIRV are exactly as before. */

  /* Reflect = "read the SPIR-V and tell me what it uses". No manual counts. */
  SDL_ShaderCross_GraphicsShaderMetadata *vres =
      SDL_ShaderCross_ReflectGraphicsSPIRV(vi.bytecode, vi.bytecode_size, 0);
  SDL_ShaderCross_GraphicsShaderMetadata *fres =
      SDL_ShaderCross_ReflectGraphicsSPIRV(fi.bytecode, fi.bytecode_size, 0);
  SDL_ShaderCross_ComputePipelineMetadata *cmeta =
      SDL_ShaderCross_ReflectComputeSPIRV(ci.bytecode, ci.bytecode_size, 0);

  SDL_GPUShader *vs = SDL_ShaderCross_CompileGraphicsShaderFromSPIRV(
      dev, &vi, &vres->resource_info, 0);
  SDL_GPUShader *fs = SDL_ShaderCross_CompileGraphicsShaderFromSPIRV(
      dev, &fi, &fres->resource_info, 0);
  SDL_GPUComputePipeline *cp =
      SDL_ShaderCross_CompileComputePipelineFromSPIRV(dev, &ci, cmeta, 0);

  /* The reflected structs were SDL_malloc'd; the compile calls copy what they
   * need, so free them now. (The SPIR-V arrays themselves are static — don't
   * free.) */
  SDL_free(vres);
  SDL_free(fres);
  SDL_free(cmeta);

  /* 3. The one resource: a 16-byte buffer holding a single vec4. --------- */
  /* Compute writes it (COMPUTE_STORAGE_WRITE); fragment reads it
   * (GRAPHICS_STORAGE_READ). std430: one vec4 is 16-byte aligned. */
  SDL_GPUBuffer *colorbuf = SDL_CreateGPUBuffer(
      dev, &(SDL_GPUBufferCreateInfo){
               .usage = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE |
                        SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
               .size = 16});

  /* 4. Graphics pipeline: describes how the triangle is drawn. ----------- */
  SDL_GPUColorTargetDescription ct = {
      .format = SDL_GetGPUSwapchainTextureFormat(dev, window)};
  SDL_GPUGraphicsPipeline *pipe = SDL_CreateGPUGraphicsPipeline(
      dev, &(SDL_GPUGraphicsPipelineCreateInfo){
               .vertex_shader = vs,
               .fragment_shader = fs,
               .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
               /* no vertex_input_state: positions come from gl_VertexIndex */
               .target_info = {.num_color_targets = 1,
                               .color_target_descriptions = &ct}});
  /* The pipeline keeps its own reference; drop our shader handles. */
  SDL_ReleaseGPUShader(dev, vs);
  SDL_ReleaseGPUShader(dev, fs);

  /* 5. Frame loop. ------------------------------------------------------- */
  for (;;) {
    SDL_Event e;
    while (SDL_PollEvent(&e))
      if (e.type == SDL_EVENT_QUIT)
        goto done;

    /* A command buffer = a list of GPU commands we record, then submit. */
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(dev);

    /* Get the image we may draw to this frame (the swapchain texture). */
    SDL_GPUTexture *target;
    Uint32 w, h;
    SDL_AcquireGPUSwapchainTexture(cmd, window, &target, &w, &h);
    if (!target) { /* minimized/occluded: nothing to draw */
      /* Cancel is only legal because NO swapchain texture was acquired. */
      SDL_CancelGPUCommandBuffer(cmd);
      continue;
    }

    /* -- compute pass: run the compute shader once ------------------- */
    /* Read-WRITE storage buffers are bound right here in BeginPass. */
    SDL_GPUStorageBufferReadWriteBinding rw = {.buffer = colorbuf};
    SDL_GPUComputePass *comp = SDL_BeginGPUComputePass(cmd, NULL, 0, &rw, 1);
    SDL_BindGPUComputePipeline(comp, cp);  /* select the compute shader  */
    SDL_DispatchGPUCompute(comp, 1, 1, 1); /* launch one 1x1x1 workgroup */
    SDL_EndGPUComputePass(comp);

    /* -- render pass: draw the fullscreen triangle ------------------- */
    SDL_GPUColorTargetInfo tgt = {
        .texture = target,
        .load_op = SDL_GPU_LOADOP_CLEAR,   /* clear at pass start        */
        .store_op = SDL_GPU_STOREOP_STORE, /* keep result for present    */
        .clear_color = {0, 0, 0, 1}};
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cmd, &tgt, 1, NULL);
    SDL_BindGPUGraphicsPipeline(rp, pipe);
    /* Fragment reads the buffer as a READ-ONLY storage buffer. */
    SDL_BindGPUFragmentStorageBuffers(rp, 0, &colorbuf, 1);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0); /* 3 vertices, 1 instance     */
    SDL_EndGPURenderPass(rp);

    /* Hand the recorded commands to the GPU; this also presents. */
    SDL_SubmitGPUCommandBuffer(cmd);
  }

done:
  /* 6. Cleanup: release everything before destroying the device. --------- */
  SDL_ReleaseGPUBuffer(dev, colorbuf);
  SDL_ReleaseGPUComputePipeline(dev, cp);
  SDL_ReleaseGPUGraphicsPipeline(dev, pipe);
  SDL_ReleaseWindowFromGPUDevice(dev, window);
  SDL_DestroyWindow(window);
  SDL_DestroyGPUDevice(dev);
  SDL_ShaderCross_Quit();
  SDL_Quit();
  return 0;
}
