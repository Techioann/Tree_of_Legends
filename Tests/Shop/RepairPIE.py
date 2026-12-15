"""Axe repair test (DT_Axe "Cost" / "Repair Cost", UTOLCutTraceComponent RepairAxe / GetShopSlotState / ShopSlotPressed).
Run from the editor Cmd box during single-player PIE:
    py "<project>/Tests/Shop/RepairPIE.py"
Expected prices (user decision 02.12): Wa (Wooden Axe) cost 0, repair 0; Sw (Iron Axe) cost 15, repair 5.
Checks:
  - DT_Axe prices,
  - worn Wooden: button "REPAIR FREE" enabled, press -> full durability, money unchanged,
  - full Wooden: "EQUIPPED" disabled, RepairAxe does nothing,
  - Iron slot while Wooden is equipped: "BUY", enabled only with >= 15, press -> Iron equipped, -15,
  - Iron repair cost proportional to missing durability: 0 -> $5, 50 -> $2.50, 99 -> $0.05, 30 -> $3.50,
  - Iron at 30 with 3 money: "REPAIR $3.50" disabled, RepairAxe rejected (durability and money unchanged),
  - Iron at 30 with 12 money: enabled, press -> full durability, money 8.50; Iron at 99 with 1 -> 0.95,
  - Wooden slot while Iron is equipped: "FREE" enabled.
Restores the equipped axe, its durability and the money. Writes Saved/ShopRepairPIEResults.json. Only touches PIE."""
import unreal, json
from pathlib import Path
out = Path(unreal.Paths.project_saved_dir()) / 'ShopRepairPIEResults.json'
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
pawn = unreal.GameplayStatics.get_player_character(world, 0)
cut = pawn.get_component_by_class(unreal.TOLCutTraceComponent)
stats = pawn.get_component_by_class(unreal.load_class(None, '/Game/Blueprints/Components/BPC_PlayerStats.BPC_PlayerStats_C'))
table = unreal.load_asset('/Game/Data/DT_Axe.DT_Axe')
DTL = unreal.DataTableFunctionLibrary
WA = unreal.DataTableRowHandle(data_table=table, row_name='Wa')
SW = unreal.DataTableRowHandle(data_table=table, row_name='Sw')

def column(name):
    names = [str(n) for n in DTL.get_data_table_row_names(table)]
    return dict(zip(names, [float(v) for v in DTL.get_data_table_column_as_string(table, name)]))

def money():
    return float(stats.get_editor_property('Money Current'))

def set_money(v):
    stats.call_method('Money ADD', (v - money(),))

def dur():
    return float(cut.get_editor_property('ToolDurability'))

def equipped():
    return str(cut.get_editor_property('AxeData').row_name)

def state(h):
    text, enabled = cut.get_shop_slot_state(h)
    return str(text), bool(enabled)

checks = []
def check(name, ok, **info):
    checks.append(dict(name=name, ok=bool(ok), **info))

orig_row = cut.get_editor_property('AxeData')
orig_dur = dur()
orig_money = money()
try:
    cost, repair = column('Cost'), column('Repair Cost')
    check('prices', cost.get('Wa') == 0 and repair.get('Wa') == 0 and cost.get('Sw') == 15 and repair.get('Sw') == 5,
          cost=cost, repair=repair)

    cut.equip_axe(WA, 40.0); set_money(0)
    s = state(WA)
    check('worn wooden button', s == ('REPAIR FREE', True), state=s)
    cut.shop_slot_pressed(WA)
    check('wooden free repair', dur() == 100 and money() == 0, durability=dur(), money=money())
    s = state(WA)
    check('full wooden button', s == ('EQUIPPED', False), state=s)
    cut.repair_axe()
    check('full wooden repair ignored', dur() == 100 and money() == 0, durability=dur(), money=money())

    set_money(10)
    s = state(SW)
    check('iron buy disabled at 10', s == ('BUY', False), state=s)
    set_money(20)
    s = state(SW)
    check('iron buy enabled at 20', s == ('BUY', True), state=s)
    cut.shop_slot_pressed(SW)
    check('iron bought for 15', equipped() == 'Sw' and money() == 5 and dur() == 100,
          equipped=equipped(), money=money(), durability=dur())

    # Repair cost is proportional to the missing durability (full "Repair Cost" at 0), rounded up to cents.
    set_money(100)
    for d, want_cost, want_text in ((0.0, 5.0, 'REPAIR $5'), (50.0, 2.5, 'REPAIR $2.50'),
                                    (99.0, 0.05, 'REPAIR $0.05'), (30.0, 3.5, 'REPAIR $3.50')):
        cut.equip_axe(SW, d)
        c, s = float(cut.get_axe_repair_cost()), state(SW)
        check('iron cost at %g' % d, abs(c - want_cost) < 1e-9 and s == (want_text, True), cost=c, state=s)

    cut.equip_axe(SW, 30.0); set_money(3)
    s = state(SW)
    check('iron repair disabled at 3', s == ('REPAIR $3.50', False), state=s)
    cut.repair_axe()
    check('iron repair rejected at 3', dur() == 30 and money() == 3, durability=dur(), money=money())
    set_money(12)
    s = state(SW)
    check('iron repair enabled at 12', s == ('REPAIR $3.50', True), state=s)
    cut.shop_slot_pressed(SW)
    check('iron repaired for 3.50', dur() == 100 and abs(money() - 8.5) < 1e-6, durability=dur(), money=money())

    cut.equip_axe(SW, 99.0); set_money(1)
    cut.shop_slot_pressed(SW)
    check('iron 99 repaired for 0.05', dur() == 100 and abs(money() - 0.95) < 1e-4, durability=dur(), money=money())

    s = state(WA)
    check('wooden free while iron equipped', s == ('FREE', True), state=s)
finally:
    if orig_row.data_table:
        cut.equip_axe(orig_row, orig_dur)
    set_money(orig_money)
r = {'checks': checks,
     'restored': {'row': equipped(), 'durability': dur(), 'money': money()}}
r['result'] = 'PASS' if checks and all(c['ok'] for c in checks) else 'FAIL'
out.write_text(json.dumps(r, indent=1, default=str))
unreal.log('ShopRepairPIE: %s (%d/%d)' % (r['result'], sum(c['ok'] for c in checks), len(checks)))
