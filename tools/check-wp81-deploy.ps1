# Would the Windows Phone 8.1 deployment tool take this package?
#
# "Windows Phone Application Deployment (8.1)" (AppDeploy.exe) and
# AppDeployCmd.exe deploy through Microsoft.Phone.Tools.Deploy.dll. For an
# .appx and a phone it does this on the PC, in this order, before the phone
# gets anything (docs\qt-architecture.md, the build section):
#
#   1. reads AppxManifest.xml with XmlSerializer: no Properties, no
#      OSMinVersion, an unknown Capability name or processor architecture
#      stop it with a bare .NET error;
#   2. refuses any package but a framework whose embedded signature
#      verifies on this PC (WinVerifyTrust: a certificate this PC trusts):
#      "A packaging error prevented this application from installing."
#      The phone never gets that signature (step 5), so the WP8.1 package
#      is built unsigned (src\app\WhatsApp.Qt.vcxproj);
#   3. finds every PackageDependency: the first *.appx with that name and
#      at least that version in the package's folder (subfolders too), then
#      Dependencies\<arch>, Dependencies, the SDK. It does not look at the
#      architecture, and a dependency it does not find is left out without
#      a word (the phone then refuses the install unless it has it);
#   4. "deployment optimization": makeappx unpack, then crossgen
#      (MDILXAPCompile) over every .dll, .exe and .winmd. A native image is
#      passed over; a .winmd crossgen cannot load stops it with "Deployment
#      optimization failed due to an assembly that's not valid" - for one,
#      a public WinRT type outside the namespace its .winmd is named after
#      (QtXaml.Q in WhatsApp.winmd);
#   5. makeappx pack of the result, unsigned: that is what the phone gets.
#
# This runs the same steps here, without a phone (temporary files go to
# %TEMP%), and goes on past a refusal to show everything at once:
#
#     tools\check-wp81-deploy.ps1                   the newest package in src\app\bin\wp81
#     tools\check-wp81-deploy.ps1 -Package x.appx
#
# Exit code 0: the tool will go on to install it; 1: it will refuse it (a
# signed package: on this PC, or on any PC that trusts its signer); 2: no
# Windows Phone 8.1 SDK here (nothing checked).
#
# Not checked: the phone's side (connection, developer unlock, the install).
# Install mode - the tool's window, AppDeployCmd /install and /installlaunch
# - uninstalls the installed app first, with its data; /update and
# /updatelaunch keep it (README.md).
param([string]$Package)

function Get-ToolRegValue([string]$key, [string]$name) {
    # the tool is a 32-bit process: its HKLM\Software is WOW6432Node here
    foreach ($k in @("HKLM:\SOFTWARE\WOW6432Node\$key", "HKLM:\SOFTWARE\$key")) {
        $v = (Get-ItemProperty -Path $k -Name $name -ErrorAction SilentlyContinue).$name
        if ($v) { return $v }
    }
    return $null
}

# The tool's own folders: Microsoft.Phone.Tools.Common Constants (the SDK,
# where an .appx goes to Tools\MDILXapCompile) and MakeAppxUtil (makeappx).
$sdkRoot = Get-ToolRegValue 'Microsoft\Microsoft SDKs\WindowsPhoneApp\v8.1\Install Path' 'Install Path'
$mdil = $null
if ($sdkRoot) { $mdil = Join-Path $sdkRoot 'Tools\MDILXapCompile' }
if (-not $mdil -or -not (Test-Path (Join-Path $mdil 'MDILXAPCompile.exe'))) {
    Write-Host 'check-wp81-deploy: no Windows Phone 8.1 SDK (WindowsPhoneApp v8.1, Tools\MDILXapCompile) here, nothing checked'
    exit 2
}
$makeappx = $null
$kits = Get-ToolRegValue 'Microsoft\Windows Kits\Installed Roots' 'KitsRoot81'
if ($kits -and (Test-Path (Join-Path $kits 'bin\x86\MakeAppx.exe'))) { $makeappx = Join-Path $kits 'bin\x86\MakeAppx.exe' }

if (-not $Package) {
    $bin = Join-Path (Split-Path -Parent $PSScriptRoot) 'src\app\bin\wp81'
    $newest = Get-ChildItem $bin -Recurse -Filter *.appx -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -notmatch '\\Dependencies\\' -and $_.Name -notmatch '_Optimized\.appx$' } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $newest) { Write-Host "check-wp81-deploy: no package under $bin"; exit 1 }
    $Package = $newest.FullName
}
$Package = (Resolve-Path $Package).Path
if ([System.IO.Path]::GetExtension($Package) -ne '.appx') {
    Write-Host "check-wp81-deploy: $Package is not an .appx; only an .appx is checked"
    exit 1
}

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

# Microsoft.Phone.Tools.Common.WinTrust.VerifyEmbeddedSignature, the same
# call: WINTRUST_ACTION_GENERIC_VERIFY_V2 on the file, no UI, no revocation,
# WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT (+ WTD_DISABLE_MD2_MD4 after
# Windows 7), no state kept. The tool refuses the package when it returns 0.
if (-not ('WaDeployCheck.WinTrust' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace WaDeployCheck {
    public static class WinTrust {
        [StructLayout(LayoutKind.Sequential)]
        struct FileInfo {
            public uint cbStruct;
            public IntPtr pcwszFilePath;
            public IntPtr hFile;
            public IntPtr pgKnownSubject;
        }
        [StructLayout(LayoutKind.Sequential)]
        struct Data {
            public uint cbStruct;
            public IntPtr pPolicyCallbackData;
            public IntPtr pSIPClientData;
            public uint dwUIChoice;
            public uint fdwRevocationChecks;
            public uint dwUnionChoice;
            public IntPtr pFile;
            public uint dwStateAction;
            public IntPtr hWVTStateData;
            public IntPtr pwszURLReference;
            public uint dwProvFlags;
            public uint dwUIContext;
        }
        [DllImport("wintrust.dll", ExactSpelling = true)]
        static extern int WinVerifyTrust(IntPtr hwnd, [In] ref Guid action, [In] ref Data data);

        public static int Verify(string path) {
            Guid action = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");
            IntPtr name = Marshal.StringToCoTaskMemUni(path);
            IntPtr file = IntPtr.Zero;
            try {
                FileInfo fi = new FileInfo();
                fi.cbStruct = (uint)Marshal.SizeOf(typeof(FileInfo));
                fi.pcwszFilePath = name;
                file = Marshal.AllocCoTaskMem(Marshal.SizeOf(typeof(FileInfo)));
                Marshal.StructureToPtr(fi, file, false);
                Data d = new Data();
                d.cbStruct = (uint)Marshal.SizeOf(typeof(Data));
                d.dwUIChoice = 2;           // WTD_UI_NONE
                d.fdwRevocationChecks = 0;  // WTD_REVOKE_NONE
                d.dwUnionChoice = 1;        // WTD_CHOICE_FILE
                d.pFile = file;
                d.dwStateAction = 0;        // WTD_STATEACTION_IGNORE
                d.dwProvFlags = 0x80;       // WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT
                Version v = Environment.OSVersion.Version;
                if (v.Major > 6 || (v.Major == 6 && v.Minor > 1) ||
                    (v.Major == 6 && v.Minor == 1 && !String.IsNullOrEmpty(Environment.OSVersion.ServicePack)))
                    d.dwProvFlags |= 0x2000; // WTD_DISABLE_MD2_MD4
                d.dwUIContext = 0;          // WTD_UICONTEXT_EXECUTE
                return WinVerifyTrust(new IntPtr(-1), ref action, ref d);
            } finally {
                if (file != IntPtr.Zero) Marshal.FreeCoTaskMem(file);
                Marshal.FreeCoTaskMem(name);
            }
        }
    }
}
'@
}

$appxNs = 'http://schemas.microsoft.com/appx/2010/manifest'
$phoneNs = 'http://schemas.microsoft.com/appx/2014/phone/manifest'
$capabilities = @('internetClient', 'internetClientServer', 'privateNetworkClientServer', 'documentsLibrary',
    'picturesLibrary', 'videosLibrary', 'musicLibrary', 'enterpriseAuthentication', 'sharedUserCertificates',
    'removableStorage')

# What Utils.ReadAppManifestInfoFromAppx and Appx.Package take from a
# package; throws where the tool throws.
function Read-ToolManifest([string]$path) {
    $fs = [System.IO.File]::OpenRead($path)
    try {
        $zip = New-Object System.IO.Compression.ZipArchive($fs)
        $entry = $zip.GetEntry('AppxManifest.xml')
        if (-not $entry) { throw 'no AppxManifest.xml in it ("The package does not contain the expected manifest file.")' }
        $reader = New-Object System.IO.StreamReader($entry.Open())
        try { $xml = New-Object System.Xml.XmlDocument; $xml.LoadXml($reader.ReadToEnd()) } finally { $reader.Dispose() }
        $signed = $null -ne $zip.GetEntry('AppxSignature.p7x')
    } finally { $fs.Dispose() }
    $ns = New-Object System.Xml.XmlNamespaceManager($xml.NameTable)
    $ns.AddNamespace('m', $appxNs)
    $ns.AddNamespace('mp', $phoneNs)
    $root = $xml.DocumentElement
    if ($root.LocalName -ne 'Package' -or $root.NamespaceURI -ne $appxNs) { throw "the manifest's root is not Package of $appxNs" }
    $id = $root.SelectSingleNode('m:Identity', $ns)
    if (-not $id) { throw 'no Identity in the manifest' }
    $version = $null
    if (-not [System.Version]::TryParse($id.GetAttribute('Version'), [ref]$version)) { throw ('Identity Version "{0}" is not a version' -f $id.GetAttribute('Version')) }
    $arch = $id.GetAttribute('ProcessorArchitecture')
    if (-not $arch) { $arch = 'neutral' }
    elseif ($arch -cnotin @('x86', 'x64', 'arm', 'neutral')) { throw ('ProcessorArchitecture "{0}" is not x86, x64, arm or neutral' -f $arch) }
    $props = $root.SelectSingleNode('m:Properties', $ns)
    if (-not $props) { throw 'no Properties in the manifest' }
    $framework = $false
    $fw = $props.SelectSingleNode('m:Framework', $ns)
    if ($fw) {
        $t = $fw.InnerText.Trim()
        if ($t -cin @('true', '1')) { $framework = $true }
        elseif ($t -cnotin @('false', '0')) { throw ('Properties Framework "{0}" is not a boolean' -f $t) }
    }
    $os = $root.SelectSingleNode('m:Prerequisites/m:OSMinVersion', $ns)
    $osv = $null
    if (-not $os -or -not [System.Version]::TryParse($os.InnerText.Trim(), [ref]$osv)) { throw 'no OSMinVersion in the manifest' }
    if ($osv.Minor -lt 2) { throw ('OSMinVersion {0} gives no phone version (minor - 3 + 1 < 0)' -f $osv) }
    foreach ($c in $root.SelectNodes('m:Capabilities/m:Capability', $ns)) {
        if ($c.GetAttribute('Name') -cnotin $capabilities) { throw ('Capability "{0}" is not one the tool knows (XmlSerializer: "There is an error in XML document")' -f $c.GetAttribute('Name')) }
    }
    $phone = $root.SelectSingleNode('mp:PhoneIdentity', $ns)
    $productId = $null
    if ($phone) {
        $g = [System.Guid]::Empty
        if (-not [System.Guid]::TryParse($phone.GetAttribute('PhoneProductId'), [ref]$g)) { throw ('PhoneProductId "{0}" is not a GUID' -f $phone.GetAttribute('PhoneProductId')) }
        $productId = $g
    }
    $deps = @()
    foreach ($d in $root.SelectNodes('m:Dependencies/m:PackageDependency', $ns)) {
        $min = New-Object System.Version(0, 0)
        if ($d.GetAttribute('MinVersion') -and -not [System.Version]::TryParse($d.GetAttribute('MinVersion'), [ref]$min)) {
            throw ('PackageDependency {0} MinVersion "{1}" is not a version' -f $d.GetAttribute('Name'), $d.GetAttribute('MinVersion'))
        }
        $deps += New-Object PSObject -Property @{ Name = $d.GetAttribute('Name'); MinVersion = $min }
    }
    New-Object PSObject -Property @{
        Name = $id.GetAttribute('Name'); Version = $version; Arch = $arch; Framework = $framework
        Platform = New-Object System.Version(($osv.Major - 6 + 8), ($osv.Minor - 3 + 1))
        ProductId = $productId; Dependencies = $deps; Signed = $signed
    }
}

# DependencyFinder.GetAppDependencyPackageFileName: the first match, in the
# tool's order; every .appx met on the way is read (a broken one stops it).
function Find-ToolDependency($dep, $manifest, [string]$path) {
    $dir = [System.IO.Path]::GetDirectoryName($path)
    $deps = [System.IO.Path]::Combine($dir, 'Dependencies')
    foreach ($d in @($dir, [System.IO.Path]::Combine($deps, $manifest.Arch), $deps, $sdkRoot)) {
        if (-not [System.IO.Directory]::Exists($d)) { continue }
        foreach ($f in [System.IO.Directory]::GetFiles($d, '*.appx', [System.IO.SearchOption]::AllDirectories)) {
            if ([string]::Equals($f, $path, [System.StringComparison]::InvariantCultureIgnoreCase)) { continue }
            try { $m = Read-ToolManifest $f } catch { throw ('it reads every .appx on the way and stops at {0}: {1}' -f $f, $_.Exception.Message) }
            if ([string]::Equals($m.Name, $dep.Name, [System.StringComparison]::InvariantCultureIgnoreCase) -and $m.Version -ge $dep.MinVersion) {
                return New-Object PSObject -Property @{ File = $f; Manifest = $m }
            }
        }
    }
    return $null
}

$refusedHere = New-Object System.Collections.Generic.List[string]
$refusedElsewhere = New-Object System.Collections.Generic.List[string]
function Write-Refusal([string]$what, [string]$why, [string]$todo, [bool]$here = $true) {
    Write-Host ('  {0,-24} REFUSED: {1}' -f $what, $why)
    if ($todo) { Write-Host ('  {0,-24} {1}' -f '', $todo) }
    if ($here) { $refusedHere.Add($what) } else { $refusedElsewhere.Add($what) }
}

Write-Host "check-wp81-deploy: $Package"

# 1. The manifest.
try { $manifest = Read-ToolManifest $Package } catch {
    Write-Refusal 'AppxManifest.xml' $_.Exception.Message ''
    Write-Host 'check-wp81-deploy: the deployment tool will refuse this package: it cannot read its manifest'
    exit 1
}
$kind = 'main package'
if ($manifest.Framework) { $kind = 'framework' }
Write-Host ('  {0,-24} ok ({1} {2} {3}, {4})' -f 'AppxManifest.xml', $manifest.Name, $manifest.Version, $manifest.Arch, $kind)

# 2. The signature.
if ($manifest.Framework) {
    Write-Host ('  {0,-24} not checked (the tool does not check a framework)' -f 'signature')
} else {
    $hr = [WaDeployCheck.WinTrust]::Verify($Package)
    $signer = 'a certificate'
    if ($manifest.Signed) {
        $s = Get-AuthenticodeSignature -LiteralPath $Package
        if ($s.SignerCertificate) { $signer = '{0} ({1})' -f $s.SignerCertificate.Subject, $s.SignerCertificate.Thumbprint }
    }
    $message = '"A packaging error prevented this application from installing."'
    if ($hr -eq 0) {
        Write-Refusal 'signature' ('signed by {0}, a certificate this PC trusts (WinVerifyTrust 0x00000000): the tool answers {1}' -f $signer, $message) `
            'Build the WP8.1 package unsigned (AppxPackageSigningEnabled false in src\app\WhatsApp.Qt.vcxproj). For a package already built: deploy an unsigned repack of it (makeappx unpack /nv /p x.appx /d dir, then makeappx pack /nv /d dir /p x-unsigned.appx) - the phone gets such a repack anyway.'
    } elseif ($manifest.Signed) {
        Write-Refusal 'signature' ('signed by {0}: this PC does not trust it (WinVerifyTrust 0x{1:X8}), so the tool here takes it, but on any PC that trusts the signer it answers {2}' -f $signer, $hr, $message) `
            'The WP8.1 package is built unsigned: AppxPackageSigningEnabled false in src\app\WhatsApp.Qt.vcxproj.' $false
    } else {
        Write-Host ('  {0,-24} ok (unsigned; WinVerifyTrust 0x{1:X8})' -f 'signature', $hr)
    }
}

# 3. The dependencies.
foreach ($dep in $manifest.Dependencies) {
    try { $found = Find-ToolDependency $dep $manifest $Package } catch {
        Write-Refusal $dep.Name $_.Exception.Message 'Deploy from the package''s own AppPackages\..._Test folder, with nothing else next to it.'
        continue
    }
    if (-not $found) {
        Write-Refusal $dep.Name ('no {0} {1} or later next to the package (Dependencies\{2}) or in the SDK: the tool leaves it out without a word, and the phone refuses the install unless it has it already' -f $dep.Name, $dep.MinVersion, $manifest.Arch) `
            'Deploy from the package''s AppPackages\..._Test folder: the build puts the dependency in its Dependencies folder.'
        continue
    }
    $rel = $found.File
    $dir = [System.IO.Path]::GetDirectoryName($Package) + '\'
    if ($rel.StartsWith($dir, [System.StringComparison]::OrdinalIgnoreCase)) { $rel = $rel.Substring($dir.Length) }
    if ($found.Manifest.Arch -ne $manifest.Arch -and $found.Manifest.Arch -ne 'neutral') {
        Write-Refusal $dep.Name ('the tool takes {0} ({1}) for an {2} package: it takes the first match and does not look at the architecture' -f $rel, $found.Manifest.Arch, $manifest.Arch) `
            'Remove the other-architecture copies from the package''s folder.'
    } else {
        Write-Host ('  {0,-24} ok ({1}, {2} {3})' -f $dep.Name, $rel, $found.Manifest.Version, $found.Manifest.Arch)
    }
}

# 4 and 5. The optimization and the repack, with the tool's own folders and
# arguments (MakeAppxUtil, GenerateMDIL).
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('wp81-deploy-check-' + [System.Guid]::NewGuid().ToString('N'))
$in = Join-Path $work 'MSIL'
$out = Join-Path $work 'MDIL'
$log = Join-Path $work 'MDILXapCompileLog.txt'
[System.IO.Directory]::CreateDirectory($in) | Out-Null
[System.IO.Directory]::CreateDirectory($out) | Out-Null
try {
    $unpacked = $true
    if ($makeappx) {
        & $makeappx unpack /v /nv /p $Package /d $in 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) {
            Write-Refusal 'unpack' ('makeappx unpack failed (exit code {0}): the tool then goes on with an empty folder and installs nothing' -f $LASTEXITCODE) ''
            $unpacked = $false
        }
    } else {
        Write-Host ('  {0,-24} no Windows Kits 8.1 MakeAppx.exe here (the tool needs it too): unpacked with .NET, no repack' -f 'unpack')
        [System.IO.Compression.ZipFile]::ExtractToDirectory($Package, $in)
    }
    $optimized = $false
    if ($unpacked) {
        # crossgen's own complaints about native images go to the console: the
        # log has the verdicts
        & (Join-Path $mdil 'MDILXAPCompile.exe') "/In:$in" "/Out:$out" "/Config:$(Join-Path $mdil 'MDILXapCompileInput.xml')" "/Log:$log" /AppX 2>&1 | Out-Null
        $code = $LASTEXITCODE
        $file = ''
        $refused = @()
        if (Test-Path $log) {
            foreach ($line in [System.IO.File]::ReadAllLines($log)) {
                if ($line -match '^Processing file: (.*)$') { $file = Split-Path -Leaf $Matches[1] }
                elseif ($line -match 'rejected .* as not a managed assembly') { Write-Host ('  {0,-24} native' -f $file) }
                elseif ($line -match '^Error processing assembly') { $refused += $file }
                elseif ($line -match '^Raw error code: (\d+)') { Write-Host ('  {0,-24} REFUSED (0x{1:X8})' -f $file, [uint32]$Matches[1]) }
                elseif ($line -match '^File .* output ' -and $file -match '\.(dll|exe|winmd)$') { Write-Host ('  {0,-24} ok' -f $file) }
            }
        }
        # GenerateMDIL.Execute: 0 and 1000 are success
        if ($code -ne 0 -and $code -ne 1000) {
            Write-Refusal 'optimization' ('"Deployment optimization failed" (MDILXAPCompile exit code {0}): {1}' -f $code, ($refused -join ', ')) ''
        } else {
            $optimized = $true
        }
    }
    if ($optimized -and $makeappx) {
        $repack = Join-Path $work ([System.IO.Path]::GetFileNameWithoutExtension($Package) + '_Optimized.appx')
        & $makeappx pack /v /nv /d $out /p $repack 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $repack)) {
            Write-Refusal 'repack' ('makeappx pack failed (exit code {0}): the tool then hands the phone no package' -f $LASTEXITCODE) ''
        } else {
            $z = [System.IO.Compression.ZipFile]::OpenRead($repack)
            try { $n = $z.Entries.Count; $sig = $null -ne $z.GetEntry('AppxSignature.p7x') } finally { $z.Dispose() }
            $what = 'unsigned'
            if ($sig) { $what = 'signed' }
            Write-Host ('  {0,-24} ok ({1} files, {2}: what the phone gets)' -f 'repack', $n, $what)
        }
    }

    if ($refusedHere.Count) {
        Write-Host ('check-wp81-deploy: the deployment tool will refuse this package ({0}; it stops at the first)' -f ($refusedHere -join ', '))
        exit 1
    }
    if ($refusedElsewhere.Count) {
        Write-Host ('check-wp81-deploy: the deployment tool takes this package here, but refuses it on a PC that trusts its signer ({0})' -f ($refusedElsewhere -join ', '))
        exit 1
    }
    Write-Host 'check-wp81-deploy: ok'
    exit 0
} finally {
    if (Test-Path $work) { [System.IO.Directory]::Delete($work, $true) }
}
