"""Editor tool: moves the level viewport camera. py SetCam.py x y z pitch yaw (cm, degrees)."""
import unreal, sys
x, y, z, p, yw = [float(v) for v in sys.argv[1:6]]
unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).set_level_viewport_camera_info(unreal.Vector(x, y, z), unreal.Rotator(0, p, yw))
