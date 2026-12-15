"""Editor tool (NOT PIE): creates /Game/Materials/M_LWorld_Terrain (slope + height based landscape material, no paint layers)
and assigns it to the Landscape in the open level. Does not save the level (the material asset is saved). Writes Saved/BuildMaterial.json."""
import unreal, json, sys
from pathlib import Path
out = Path(unreal.Paths.project_saved_dir()) / 'BuildMaterial.json'
r = {}
mel = unreal.MaterialEditingLibrary
# optional args: <material name> <z offset cm added to all height thresholds> (V2 mesh terrain: M_LWorld_TerrainV2 1600)
PATH, NAME = '/Game/Materials', (sys.argv[1] if len(sys.argv) > 1 else 'M_LWorld_Terrain')
ZO = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0
full = PATH + '/' + NAME
if unreal.EditorAssetLibrary.does_asset_exist(full):
    mat = unreal.load_asset(full)
    mel.delete_all_material_expressions(mat)
else:
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())

def n(cls, x, y):
    return mel.create_material_expression(mat, cls, x, y)
def col(rgb, x, y):
    e = n(unreal.MaterialExpressionConstant3Vector, x, y); e.set_editor_property('constant', unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1)); return e
def const(v, x, y):
    e = n(unreal.MaterialExpressionConstant, x, y); e.set_editor_property('r', v); return e
def mask(src, ch, x, y):
    e = n(unreal.MaterialExpressionComponentMask, x, y)
    for c in 'rgba':
        e.set_editor_property(c, c == ch)
    mel.connect_material_expressions(src, '', e, ''); return e
def op(cls, a, b, x, y, ia='A', ib='B'):
    e = n(cls, x, y); mel.connect_material_expressions(a, '', e, ia); mel.connect_material_expressions(b, '', e, ib); return e
def sat(a, x, y):
    e = n(unreal.MaterialExpressionSaturate, x, y); mel.connect_material_expressions(a, '', e, ''); return e
def lerp(a, b, t, x, y):
    e = n(unreal.MaterialExpressionLinearInterpolate, x, y)
    mel.connect_material_expressions(a, '', e, 'A'); mel.connect_material_expressions(b, '', e, 'B'); mel.connect_material_expressions(t, '', e, 'Alpha'); return e

nz = mask(n(unreal.MaterialExpressionVertexNormalWS, -1400, -300), 'b', -1200, -300)
slope = sat(op(unreal.MaterialExpressionMultiply, op(unreal.MaterialExpressionSubtract, const(0.86, -1200, -200), nz, -1000, -250), const(7.0, -1000, -150), -800, -250), -600, -250)
wz = mask(n(unreal.MaterialExpressionWorldPosition, -1400, 100), 'b', -1200, 100)
ash = sat(op(unreal.MaterialExpressionDivide, op(unreal.MaterialExpressionSubtract, wz, const(26000 + ZO, -1200, 200), -1000, 150), const(8000, -1000, 250), -800, 150), -600, 150)
sand = sat(op(unreal.MaterialExpressionDivide, op(unreal.MaterialExpressionSubtract, const(330 + ZO, -1200, 350), wz, -1000, 350), const(150, -1000, 450), -800, 350), -600, 350)
snowish = sat(op(unreal.MaterialExpressionDivide, op(unreal.MaterialExpressionSubtract, wz, const(9000 + ZO, -1200, 520), -1000, 520), const(3000, -1000, 600), -800, 520), -600, 520)  # plateau/upland tint
grass = col((0.045, 0.11, 0.025), -600, -450)
dry = col((0.11, 0.12, 0.04), -600, -380)
rock = col((0.17, 0.155, 0.14), -600, -100)
ashc = col((0.03, 0.028, 0.026), -600, 250)
sandc = col((0.30, 0.25, 0.14), -600, 450)
# large-scale colour variation (world-space noise) so flat areas do not look uniform
noi = n(unreal.MaterialExpressionNoise, -1000, -600)
noi.set_editor_property('scale', 0.0006)
noi.set_editor_property('levels', 4)
noi.set_editor_property('output_min', 0.0)
mel.connect_material_expressions(n(unreal.MaterialExpressionWorldPosition, -1200, -600), '', noi, 'Position')
nois = sat(noi, -800, -600)
grass = lerp(grass, col((0.07, 0.13, 0.03), -600, -520), nois, -450, -520)
base = lerp(grass, dry, snowish, -350, -420)
base = lerp(base, rock, slope, -150, -250)
base = lerp(base, ashc, ash, 50, -100)
base = lerp(base, sandc, sand, 250, 50)
mel.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)
mel.connect_material_property(const(0.92, 250, 250), '', unreal.MaterialProperty.MP_ROUGHNESS)
mel.recompile_material(mat)
unreal.EditorAssetLibrary.save_asset(full)
r['material'] = full
land = [a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors() if isinstance(a, unreal.Landscape)]
r['landscapes'] = len(land)
for l in land:
    l.set_editor_property('landscape_material', mat)
r['ok'] = True
out.write_text(json.dumps(r, indent=1))
