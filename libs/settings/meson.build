# The game's settings classes: a header each, from its description (ounce tool settings)
settings_headers = []
foreach c : ['ModelSceneEnvParam', 'WaterFogParam']
  settings_headers += custom_target('settings_' + c,
    input: c + '.settings',
    output: c + '.h',
    command: [ounce_prog, 'tool', 'settings', '@INPUT@', '--out', '@OUTPUT@'])
endforeach
