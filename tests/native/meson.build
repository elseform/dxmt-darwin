add_languages('objcpp', native: true)
error_ownership = executable('metal_error_ownership', 'error_ownership.mm', 'pipeline_cache_checks.cpp',
  dependencies: [winemetal_dep, d3d11_dep],
  include_directories: [include_directories('../../src/d3d11', '../../src/util', '../../src/airconv', '../../src/dxmt', '../../src/dxgi')],
  # clang++ adds -lc++ itself and Meson adds it again for mixed C++ and
  # Objective-C++, so ld warns. The C driver adds neither; name each library once.
  link_language: 'c',
  objcpp_args: macos_min_args,
  link_args: ['-framework', 'Foundation', '-framework', 'Metal', '-lobjc', '-lc++'],
)
test('metal-error-ownership', error_ownership,
  env: ['NSZombieEnabled=YES'], timeout: 30,
)

depth_stencil_ir = metalir_generator.process('depth_stencil_vertex.metal', 'depth_stencil_fragment.metal')
depth_stencil_libraries = hexdump_generator.process(metallib_generator.process(depth_stencil_ir))
msc_depth_stencil = executable('msc_depth_stencil', 'msc_depth_stencil.cpp', depth_stencil_libraries,
  dependencies: [d3d11_dep],
  include_directories: [include_directories('../../src/d3d11', '../../src/util')],
)
test('msc-depth-stencil', msc_depth_stencil,
  env: ['DXMT_SHADER_CACHE=0', 'MTL_DEBUG_LAYER=1', 'MTL_SHADER_VALIDATION=1',
        'MTL_SHADER_VALIDATION_NAN_INF=1', 'MTL_SHADER_VALIDATION_ABORT_ON_FAULT=1',
        'MTL_SHADER_VALIDATION_REPORT_TO_STDERR=1'],
  timeout: 30,
)
