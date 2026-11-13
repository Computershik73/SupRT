"""Fresh install of the probe on an emulator and launch: deploy.py [device]"""
import subprocess, sys, os
d = r'C:\Program Files (x86)\Microsoft SDKs\Windows Phone\v8.1\Tools\AppDeploy\AppDeployCmd.exe'
here = os.path.dirname(os.path.abspath(__file__))
dev = '/targetdevice:%s' % (sys.argv[1] if len(sys.argv) > 1 else '4')
pid = '7c1e5b2a-94f3-4e8d-b2a6-c091e7d4f359'
appx = os.path.join(here, 'AppPackages', 'BoundsProbe', 'BoundsProbe_1.0.0.0_Win32_Debug_Test', 'BoundsProbe_1.0.0.0_Win32_Debug.appx')
for args in (['/uninstall', pid], ['/installlaunch', appx]):
    p = subprocess.run([d] + args + [dev], capture_output=True)
    print((p.stdout + p.stderr).decode('cp866', 'replace').strip().splitlines()[-1:])
