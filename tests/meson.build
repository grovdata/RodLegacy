# Unit tests — SDL-free

# Re-declare lodepng (idempotent in Meson) since libp.h includes lodepng.h
lodepng_test_proj = subproject('lodepng',
    default_options: ['default_library=static']
)
lodepng_test_dep = lodepng_test_proj.get_variable('lodepng_dep')

test_inc = include_directories(
    'include',          # doctest/doctest.h
    '../src',           # parsers/libp.h, parsers/carcolor.h
    '../src/include',   # toml.hpp
)

test_sources = [
    'test_main.cpp',
    'test_vectorreader.cpp',
    'test_bitmapparser.cpp',
    'test_sr_game.cpp',
    'test_hotdata_dos.cpp',
    'test_queries.cpp',
    'test_track.cpp',
    'test_strings.cpp',
    'test_record_tap.cpp',
    'test_car_system.cpp',
    'test_engine_part.cpp',
    'test_racer_pool.cpp',
    'test_reputation.cpp',
    'test_bet_acceptance.cpp',
    'test_track_gen.cpp',
    'test_aqueduct.cpp',
    'test_grudge.cpp',
    'test_race_sim.cpp',
    'test_sr2_gauge.cpp',
    'test_race_end_message.cpp',
    'test_game_clock.cpp',
    'test_game_text.cpp',
    'test_pc_speaker_fx.cpp',
    'test_save_loader.cpp',
    'test_gas_station_pump.cpp',
    'test_video.cpp',
    'test_engine_bay_layout.cpp',
    'test_sr2_engine_bay_layout.cpp',
    'test_car_carburetors.cpp',
    'test_carb_fitment.cpp',
    'test_car_haggle.cpp',
    'test_part_sale.cpp',
    'test_diner_actors.cpp',
    'test_car_engine_type.cpp',
    'test_engine_pitch.cpp',
    'test_zone_nav.cpp',
    'test_intro_player.cpp',
    'test_sr2_end_script.cpp',
    'test_config_packs.cpp',
    'test_sr2_mus.cpp',
    'test_c64_sid.cpp',
    'test_dos_art.cpp',
    '../src/audio/sr2_mus.cpp',
    '../src/audio/c64_sid.cpp',
    '../src/scenes/intro_player.cpp',
    '../src/scenes/sr2_end_script.cpp',
    '../src/car/engine_bay_layout.cpp',
    '../src/car/sr2_engine_bay_layout.cpp',
    '../src/race/track_gen.cpp',
    '../src/race/aqueduct.cpp',
    '../src/race/grudge.cpp',
    '../src/race/race_sim.cpp',
    '../src/race/sr2_gauge.cpp',
    '../src/race/race_end_message.cpp',
    '../src/parsers/libp.cpp',
    '../src/car/car_set.cpp',   # libp.cpp reads the measured wheel Y from here
    '../src/car/car_system.cpp',
    '../src/car/car_builder.cpp',
    '../src/car/car.cpp',
    '../src/race/racer_pool.cpp',
    '../src/race/bet_acceptance.cpp',
    '../src/car/car_haggle.cpp',
    '../src/core/game_clock.cpp',
    '../src/core/game_text.cpp',
    '../src/audio/pc_speaker_fx.cpp',
    '../src/core/save_loader.cpp',
    '../src/scenes/gas_station_pump.cpp',
    # carcolor.cpp intentionally excluded: libp.cpp never calls GetStandardCarColor
    # and carcolor.cpp unnecessarily includes <SDL.h>
    # types.cpp intentionally excluded: operator<(CarModel) is not called by any test
]

test_exe = executable('test_libp',
    sources: test_sources,
    include_directories: test_inc,
    # SDL headers only (SDL_Rect/SDL_Point in engine_bay_layout.h); linking
    # SDL into a test binary would drag in its main() shim.
    dependencies: [lodepng_test_dep, c64_emu_dep,
                   sdl2_dep.partial_dependency(includes: true, compile_args: true),
                   sdl2_image_dep.partial_dependency(includes: true, compile_args: true),
                   sdl2_mixer_dep.partial_dependency(includes: true, compile_args: true)],
    cpp_args: ['-std=c++17', '-O0'],
)

test('libp', test_exe)
