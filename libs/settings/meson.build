# The game's settings classes: a header each, from its description and the layout table (ounce tool settings)
settings_headers = []
foreach c : ['ModelSceneEnvParam', 'WaterFogParam']
  settings_headers += custom_target('settings_' + c,
    input: [c + '.settings', 'layout.tsv', root / 'games/oot/patches/image_symbols.h'],
    output: c + '.h',
    command: [ounce_prog, 'tool', 'settings', '@INPUT0@', '--layout', '@INPUT1@', '--image-names', '@INPUT2@', '--out', '@OUTPUT@'])
endforeach
