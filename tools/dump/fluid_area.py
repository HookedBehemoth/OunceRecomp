# The fluid (2dVolume) area parameters of a VolumeRenderer emitter (docs/graphics/fluid.md, "Areas"): the values
# `fluid_area_param_init` 0x80ebd5d0 reads into the area record, from the Vfx3 effect file's channels.
# The renderer's getter (vtable +0x18, f_81252f10) joins "<prefix>/<Name>" and looks the channel up by FarmHash64;
# the channels match "<emitter>/VolumeRenderer/<Name>" (ptcl.cityhash64). Absent names keep the constructor's
# defaults (`f_80c31c10`; DEFAULTS below, record offsets as rec = actor + 0x1c8).
# Usage: python -I tools/dump/fluid_area.py <file.vsetb.byml.zs> [eset name substring]
#   e.g. romfs/Effect/static.Nin_Ounce_NVN2.vsetb.byml.zs Env_2DVolume_KokiriForest_00
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ptcl

# (name, record offset, how the cUBO uses it)  -- fluid.md "Areas" and "Update"
PARAMS = [
    ('MainLightIntensity', 0x0, 'cMainLightColor scale'), ('ViewCorrectionFactor', 0x4, 'cViewCorrectionFactor'),
    ('DensityCorrection', 0x8, 'cInvDensityCorrection = 1/(x + g_83e6138c)'), ('MaxAlpha', 0xc, 'cMaxAlpha'),
    ('SigmaE', 0x10, 'cBaseDensity (lerped to TargetSigmaE)'), ('ScatterAnisotropy', 0x14, 'cScatterAnisotropy'),
    ('FluidHeight', 0x18, 'cFluidHeight'), ('ProbeIntensity', 0x1c, 'cProbeIntensity'),
    ('ProbeLuminanceMin', 0x20, 'cProbeLuminanceMin'), ('DynamicLightIntensity', 0x24, 'cDynamicLightIntensity'),
    ('EdgeDecrease', 0x28, 'cInvEdgeDecrease = 1/x'), ('DensityBoostRatio', 0x2c, 'cUBO 0x2c'),
    ('VolumeLevelAdd', 0x30, 'cVolumeLevelAdd'),
    ('FootStepRadiusMult', 0x34, 'force UBO'), ('FootStepIntensity', 0x38, 'force UBO'),
    ('FootStepRadius', 0x3c, 'force UBO'), ('FootStepFrame', 0x40, 'force UBO'),
    ('ShootableIntensity', 0x44, 'force UBO'), ('ShootableRadius', 0x48, 'force UBO'),
    ('ShootableFrame', 0x4c, 'force UBO'), ('WeaponIntensity', 0x50, 'force UBO'), ('WeaponRadius', 0x54, 'force UBO'),
    ('WeaponFrame', 0x58, 'force UBO'), ('BaseColor', 0x5c, 'cBaseColor'), ('Emission', 0x68, 'cEmissionColor'),
]
for i in range(3):
    b = i * 0x40
    PARAMS += [(f'IntensityTexture{i}', 0x84 + b, f'cTextureParam[{i}] +0x0'),
               (f'ScrollAddTexture{i}', 0x88 + b, f'cTextureParam[{i}] +0x10 = add*time + init'),
               (f'ScrollInitTexture{i}', 0x90 + b, ''), (f'ScaleTexture{i}', 0x98 + b, f'cTextureParam[{i}] +0x18'),
               (f'PeriodTexture{i}', 0xa0 + b, f'cTextureParam[{i}] +0x4 = 1-|1-2 frac(time/P)|'),
               (f'PhaseDiffTexture{i}', 0xa4 + b, 'not read by fluid_update'),
               (f'InitPhaseTexture{i}', 0xac + b, f'cTextureParam[{i}] +0x24 (phase B start)'),
               (f'StandardTexture{i}', 0xb0 + b, f'cTextureParam[{i}] +0x8')]
PARAMS += [('Priority', 0x1f8, 'slot / selection key'), ('HighQuality', 0x1fc, ''), ('DrawModeThin', 0x1fd, ''),
           ('EnableVolumeRender', 0x1fe, 'depth / fog draw gate'), ('EnableForceY', 0x200, 'TYPE 14 / FORCE_Y'),
           ('FlowMapIndoorAttenuation', 0x201, 'cFlowMapIndoorAttenuation'), ('InnerRoomFix', 0x202, 'cInnerMaskType'),
           ('PreCalc', 0x203, ''), ('ForcedY', 0x204, 'cUBO 0x26c'), ('WorldWindMultiplier', 0x208, 'cWorldWindParam.w'),
           ('ForceCalc', 0x20c, ''), ('OverwriteCameraRadius', 0x210, 'cUBO 0x8c source select'),
           ('CameraRadius', 0x214, 'cUBO 0x8c when Overwrite'), ('EnableResetOnSwitch', 0x218, 'sim reset gate'),
           ('EnableInterpolation', None, 'actor +0x3ea'), ('InterpolationBasePosition', None, 'actor +0x3ec'),
           ('InterpolationVectorDir', None, 'actor +0x3f8'), ('InterpolationDistance', None, 'actor +0x404'),
           ('TargetSigmaE', None, 'actor +0x408'),
           ('TargetScaleTexture0', None, 'actor +0x40c, read with the float getter (no effect when float2: C capture)'),
           ('TargetIntensityTexture2', None, 'actor +0x410')]


def main():
    path = sys.argv[1]
    want = sys.argv[2] if len(sys.argv) > 2 else ''
    _, tex, blob = ptcl.load_outer(open(path, 'rb').read())
    for es in ptcl.Ptcl(blob).esets():
        if want not in es['name']: continue
        for e in es['emitters']:
            rs = [r for r in e['renderers'] if r['type'] == 'VolumeRenderer']
            if not rs: continue
            print(f'{es["name"]} / {e["name"]}: textures',
                  ', '.join(f'{a}={tex.get(int(b), b) if b.isdigit() else b}' for a, b in rs[0].get('tables', {}).get('textures', [])))
            hs = {c['hash']: c for c in e['channels']}
            for name, off, use in PARAMS:
                c = hs.get(ptcl.cityhash64(f'{e["name"]}/VolumeRenderer/{name}'.encode()))
                val = c['value'] if c else '(absent: ctor default)'
                if isinstance(val, list): val = '(' + ', '.join('%g' % v for v in val) + ')'
                elif isinstance(val, float): val = '%g' % val
                print(f'  {"rec+0x%03x" % off if off is not None else "        "}  {name:26} {val!s:28} {use}')


if __name__ == '__main__':
    main()
