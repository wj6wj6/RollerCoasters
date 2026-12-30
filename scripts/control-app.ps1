#Requires -Version 7.4
<#
Drives the built program for verification, so checks are the same every time
instead of hand-made scripts. Evidence (PNG screenshots and logs) goes to
out/verify/, which is not committed.

  pwsh -File scripts/control-app.ps1 doctor
  pwsh -File scripts/control-app.ps1 screenshot -Name night -AppArgs '--time','22'
  pwsh -File scripts/control-app.ps1 smoke                 # every scenario below
  pwsh -File scripts/control-app.ps1 smoke -Only cameras   # the scenarios named cameras-*
  pwsh -File scripts/control-app.ps1 benchmark -Name lit -AppArgs '--camera','world'
  pwsh -File scripts/control-app.ps1 benchmark -Name island-chase   # a fixed scene, see $Benchmarks
  pwsh -File scripts/control-app.ps1 benchmark -Name fg-4x-validation   # foreground, RTX 50 + Vulkan SDK
  pwsh -File scripts/control-app.ps1 start -AppArgs '--camera','fly'
  pwsh -File scripts/control-app.ps1 stop
  pwsh -File scripts/control-app.ps1 clean

The program's own exit codes (src/App/AppControl.h): 0 passed, 1 a check failed,
2 wrong command line. A scenario states which code it expects, so the error
paths are checked as well as the happy ones.
#>
param(
    [Parameter(Position = 0, Mandatory)]
    [ValidateSet('doctor', 'screenshot', 'benchmark', 'smoke', 'start', 'stop', 'clean', 'list')]
    [string] $Command,
    [string] $Name = 'shot',
    [string[]] $AppArgs = @(),
    [string] $Only = '',
    [ValidateSet('Debug', 'Release')]
    [string] $Config = 'Release',
    # The program to drive; found under out/ when not given.
    [string] $Exe = '',
    [string] $ReviewPack = '',
    [switch] $BuiltIn
)
. "$PSScriptRoot/common.ps1"

$VerifyDir = Join-Path $ProjectRoot 'out/verify'
$PidFile = Join-Path $VerifyDir 'app.pid'

# name, arguments, the exit code expected. Screenshots are named after the scenario.
$Scenarios = @(
    @{ Name = 'doctor'; Args = @('--doctor'); Expect = 0 }
    @{ Name = 'biome-goat'; Args = @('--tour-at', '14.85', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'biome-strider-vulkan'; Args = @('--tour-at', '32.1', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'biome-strider'; Args = @('--tour-at', '32.1', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'biome-panda'; Args = @('--tour-at', '46.27', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog'; Args = @('--tour-at', '51.15', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-vulkan-50.9'; Args = @('--tour-at', '50.9', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-vulkan-51.15'; Args = @('--tour-at', '51.15', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-vulkan-51.35'; Args = @('--tour-at', '51.35', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-vulkan-51.6'; Args = @('--tour-at', '51.6', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-opengl-50.9'; Args = @('--tour-at', '50.9', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-opengl-51.15'; Args = @('--tour-at', '51.15', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-opengl-51.35'; Args = @('--tour-at', '51.35', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'biome-frog-opengl-51.6'; Args = @('--tour-at', '51.6', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-orchard'; Args = @('--tour-at', '4.55', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-snow'; Args = @('--tour-at', '14.6', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-bamboo'; Args = @('--tour-at', '46.1', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-canopy'; Args = @('--graphics', 'high', '--fly', '4,10,-37,-65,15', '--time', '14', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-canopy-vulkan'; Args = @('--graphics', 'high', '--fly', '4,10,-37,-65,15', '--time', '14', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-petals-bend'; Args = @('--graphics', 'high', '--tour-at', '58', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-petals-bend-vulkan'; Args = @('--graphics', 'high', '--tour-at', '58', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-petals-chase'; Args = @('--graphics', 'high', '--tour-at', '58', '--camera', 'chase', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-petals'; Args = @('--graphics', 'high', '--tour-at', '57.2', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-petals-vulkan'; Args = @('--graphics', 'high', '--tour-at', '57.2', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-scatter'; Args = @('--tour-at', '46.2', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'wildlife-parrots'; Args = @('--tour-at', '46.55', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'dry-mouth'; Args = @('--test-steps', 'past,tunnel-mouth,view', '--frames', '100', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'dry-ruins'; Args = @('--test-steps', 'tunnel-inside,view', '--frames', '100', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'dry-hall'; Args = @('--test-steps', 'station-sunken,foot,view', '--frames', '100', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'dry-opening'; Args = @('--test-steps', 'tunnel-mouth', '--frames', '100', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'dry-window'; Args = @('--test-steps', 'past,tunnel-inside,view', '--frames', '100', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'ride-expedition-start'; Args = @('--journey-ride', '2', '--frames', '4', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'ride-expedition-approach'; Args = @('--journey-ride', '1', '--frames', '4', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'ride-expedition-bridge'; Args = @('--journey-ride', '6', '--frames', '4', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'ride-expedition-build'; Args = @('--journey-ride', '15', '--test-steps', 'left-down,0.5,left-up,2', '--frames', '4', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'ride-expedition-wait'; Args = @('--journey-ride', '15', '--frames', '4', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-start'; Args = @('--journey', '2', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-wheels'; Args = @('--journey', '11', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-town'; Args = @('--journey', '19', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-coast'; Args = @('--journey', '34', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-strait'; Args = @('--journey', '40', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-tunnel'; Args = @('--journey', '47', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-tunnel-out'; Args = @('--journey', '56', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-alone'; Args = @('--journey', '64', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-title'; Args = @('--journey', '74', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-handed-over'; Args = @('--journey', '95', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-rt'; Args = @('--journey', '34', '--ray-shadows', 'on', '--ray-reflections', 'on', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    # the test mode's own buttons (F9 in the game; JourneyTestMode.cpp has their names)
    @{ Name = 'journey-test-past'; Args = @('--test-steps', 'past,station-harbour,2', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-ruined'; Args = @('--test-steps', 'station-harbour,2', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-canyon'; Args = @('--test-steps', 'past,cars-6,station-canyon,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-crossing'; Args = @('--test-steps', 'to-canyon,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-whole'; Args = @('--test-steps', 'all-whole,to-canyon,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-walk'; Args = @('--test-steps', 'past,station-glimmer,foot,view,w,2.4', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-dive'; Args = @('--test-steps', 'tunnel-outside,view,w,2', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-tunnel'; Args = @('--test-steps', 'past,tunnel-inside,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-finale'; Args = @('--test-steps', 'finale,6', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-test-panel'; Args = @('--test-mode', '--test-steps', 'past,station-glimmer,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    # worked by hand, coupled, found and rung (ADR 0048)
    @{ Name = 'journey-hands-signal'; Args = @('--test-steps', 'ruined,noon,clear,to-signal,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-hands-lever'; Args = @('--test-steps', 'ruined,noon,clear,at-signal,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-hands-swing'; Args = @('--test-steps', 'ruined,noon,clear,to-swing,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-hands-swung'; Args = @('--test-steps', 'ruined,noon,clear,swing,to-swing,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-hands-valve'; Args = @('--test-steps', 'ruined,noon,clear,at-gate,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-hands-box'; Args = @('--test-steps', 'ruined,noon,clear,at-box,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-hands-beacon'; Args = @('--test-steps', 'ruined,noon,clear,at-beacon,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-car-works'; Args = @('--test-steps', 'ruined,noon,clear,yard-works,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-car-tender'; Args = @('--test-steps', 'ruined,noon,clear,yard-tender,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-car-view'; Args = @('--test-steps', 'ruined,noon,clear,yard-view,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-car-coupled'; Args = @('--test-steps', 'ruined,noon,clear,car-works,car-tender,car-view,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-find-helmet'; Args = @('--test-steps', 'ruined,noon,clear,to-helmet,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-find-sail'; Args = @('--test-steps', 'ruined,noon,clear,to-sail,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-bell'; Args = @('--test-steps', 'ruined,noon,clear,to-bell,1', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'journey-bell-market'; Args = @('--test-steps', 'ruined,noon,clear,bell,echo,4', '--frames', '90', '--graphics', 'medium', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-garden-vulkan-2.5'; Args = @('--tour-at', '2.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-garden-vulkan-3.5'; Args = @('--tour-at', '3.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-garden-vulkan-4.2'; Args = @('--tour-at', '4.2', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-garden-opengl-2.5'; Args = @('--tour-at', '2.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-garden-opengl-3.5'; Args = @('--tour-at', '3.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-garden-opengl-4.2'; Args = @('--tour-at', '4.2', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-afterglow-vulkan-119.1'; Args = @('--tour-at', '119.1', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-afterglow-vulkan-119.44'; Args = @('--tour-at', '119.44', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-afterglow-vulkan-119.99'; Args = @('--tour-at', '119.99', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-afterglow-opengl-119.1'; Args = @('--tour-at', '119.1', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-afterglow-opengl-119.44'; Args = @('--tour-at', '119.44', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-afterglow-opengl-119.99'; Args = @('--tour-at', '119.99', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-sky-vulkan-104.8'; Args = @('--tour-at', '104.8', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-sky-vulkan-112.3'; Args = @('--tour-at', '112.3', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-sky-vulkan-119.8'; Args = @('--tour-at', '119.8', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-sky-opengl-104.8'; Args = @('--tour-at', '104.8', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-sky-opengl-112.3'; Args = @('--tour-at', '112.3', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-sky-opengl-119.8'; Args = @('--tour-at', '119.8', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-vulkan-3.5'; Args = @('--tour-at', '3.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-vulkan-64'; Args = @('--tour-at', '64', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-vulkan-82.5'; Args = @('--tour-at', '82.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-vulkan-94.5'; Args = @('--tour-at', '94.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-vulkan-96'; Args = @('--tour-at', '96', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-vulkan-107.8'; Args = @('--tour-at', '107.8', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-opengl-3.5'; Args = @('--tour-at', '3.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-opengl-64'; Args = @('--tour-at', '64', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-opengl-82.5'; Args = @('--tour-at', '82.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-opengl-94.5'; Args = @('--tour-at', '94.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-opengl-96'; Args = @('--tour-at', '96', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-glow-opengl-107.8'; Args = @('--tour-at', '107.8', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-rails'; Args = @('--tour-at', '1.42', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-start'; Args = @('--tour-at', '2.5', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-ember'; Args = @('--tour-at', '32.95', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-fear'; Args = @('--tour-at', '41.5', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-whale'; Args = @('--tour-at', '81.5', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-dark'; Args = @('--tour-at', '94.4', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-back'; Args = @('--tour-at', '95.85', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-home'; Args = @('--tour-at', '107.8', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'story-dragon'; Args = @('--tour-at', '115.7', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'story-end'; Args = @('--tour-at', '120', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-handoff'; Args = @('--tour-at', '44.24', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-pull'; Args = @('--tour-at', '40.1', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-rebuild-vulkan-0.9'; Args = @('--tour-at', '0.9', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-rebuild-vulkan-3.5'; Args = @('--tour-at', '3.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-rebuild-vulkan-6.1'; Args = @('--tour-at', '6.1', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-rebuild-opengl-0.9'; Args = @('--tour-at', '0.9', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-rebuild-opengl-3.5'; Args = @('--tour-at', '3.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-rebuild-opengl-6.1'; Args = @('--tour-at', '6.1', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-fracture-vulkan-41.2'; Args = @('--tour-at', '41.2', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-fracture-vulkan-41.56'; Args = @('--tour-at', '41.56', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-fracture-vulkan-41.9'; Args = @('--tour-at', '41.9', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-fracture-opengl-41.2'; Args = @('--tour-at', '41.2', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-fracture-opengl-41.56'; Args = @('--tour-at', '41.56', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-fracture-opengl-41.9'; Args = @('--tour-at', '41.9', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'rail-assembly-opengl-0.9'; Args = @('--tour-at', '0.9', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'rail-assembly-opengl-3.5'; Args = @('--tour-at', '3.5', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'rail-assembly-opengl-6.1'; Args = @('--tour-at', '6.1', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'rail-assembly-vulkan-0.9'; Args = @('--tour-at', '0.9', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'rail-assembly-vulkan-3.5'; Args = @('--tour-at', '3.5', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'rail-assembly-vulkan-6.1'; Args = @('--tour-at', '6.1', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'ride-cost-launch'; Args = @('--tour-at', '0.3', '--director', '--renderer', 'vulkan', '--graphics', 'high', '--size', '1920x1080'); Expect = 0; Shot = $true }
    @{ Name = 'ride-cost-bridge'; Args = @('--tour-at', '1.42', '--director', '--renderer', 'vulkan', '--graphics', 'high', '--size', '1920x1080'); Expect = 0; Shot = $true }
    @{ Name = 'ride-cost-approach'; Args = @('--tour-at', '40.6', '--director', '--renderer', 'vulkan', '--graphics', 'high', '--size', '1920x1080'); Expect = 0; Shot = $true }
    @{ Name = 'ride-cost-dragon'; Args = @('--tour-at', '41.7', '--director', '--renderer', 'vulkan', '--graphics', 'high', '--size', '1920x1080'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-dragon'; Args = @('--tour-at', '41.7', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-fly-opengl'; Args = @('--tour-at', '42.12', '--fly', '148.668,64.115,-269.212,19.8,-29.65', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-fly-vulkan'; Args = @('--tour-at', '42.12', '--fly', '148.668,64.115,-269.212,19.8,-29.65', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-return'; Args = @('--tour-at', '43.4', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-coral-opengl'; Args = @('--graphics', 'high', '--tour-at', '64', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-coral-vulkan'; Args = @('--graphics', 'high', '--tour-at', '64', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-beacons-opengl'; Args = @('--graphics', 'high', '--tour-at', '105.7', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-beacons-vulkan'; Args = @('--graphics', 'high', '--tour-at', '105.7', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-first-shell-opengl'; Args = @('--graphics', 'high', '--tour-at', '107', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-first-shell-vulkan'; Args = @('--graphics', 'high', '--tour-at', '107', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-reef'; Args = @('--tour-at', '81.2', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-bay'; Args = @('--tour-at', '111.5', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-auto-finale'; Args = @('--tour-at', '118', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-chase-arch'; Args = @('--tour-at', '41.7', '--camera', 'chase', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-chase-reef'; Args = @('--tour-at', '81.8', '--camera', 'chase', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-chase-tunnel'; Args = @('--tour-at', '95.9', '--camera', 'chase', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-chase-finale'; Args = @('--tour-at', '118', '--camera', 'chase', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-forest'; Args = @('--tour-at', '40.72', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-mine-pass'; Args = @('--tour-at', '34.8', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-mine-pass-vulkan'; Args = @('--tour-at', '34.8', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-mine-split'; Args = @('--tour-at', '35.9', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-mine-hit'; Args = @('--tour-at', '36.16', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-mine-blast'; Args = @('--tour-at', '36.38', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-mine-smoke'; Args = @('--tour-at', '36.65', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'flock-rise'; Args = @('--tour-at', '40.05', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'flock-scatter'; Args = @('--tour-at', '40.45', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'flock-dive'; Args = @('--tour-at', '40.72', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'flock-clear'; Args = @('--tour-at', '41.1', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-canopy'; Args = @('--tour-at', '40.72', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-wing-shadow-gl'; Args = @('--tour-at', '42.3', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-wing-shadow-vk'; Args = @('--tour-at', '42.3', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-wingspan'; Args = @('--tour-at', '42', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-emerge'; Args = @('--tour-at', '40.53', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-leaves'; Args = @('--tour-at', '40.66', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-arch'; Args = @('--tour-at', '40.4', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-impact'; Args = @('--tour-at', '41.2', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-wings'; Args = @('--tour-at', '41.45', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-dragon'; Args = @('--tour-at', '41.7', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-reveal'; Args = @('--tour-at', '40.93', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-glide'; Args = @('--tour-at', '42.05', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-overhead'; Args = @('--tour-at', '41.81', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-wing-clearance'; Args = @('--tour-at', '41.98', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-clear'; Args = @('--tour-at', '42.2'); Expect = 0; Shot = $true }
    @{ Name = 'pace-goat'; Args = @('--tour-elapsed', '21.7', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'pace-bamboo'; Args = @('--tour-elapsed', '66.6', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'pace-reef'; Args = @('--tour-elapsed', '135.5', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'seek-opengl-130.5'; Args = @('--tour-elapsed', '130.5', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-opengl-135.5'; Args = @('--tour-elapsed', '135.5', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-opengl-140.5'; Args = @('--tour-elapsed', '140.5', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-opengl-190.22'; Args = @('--tour-elapsed', '190.22', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-vulkan-130.5'; Args = @('--tour-elapsed', '130.5', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-vulkan-135.5'; Args = @('--tour-elapsed', '135.5', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-vulkan-140.5'; Args = @('--tour-elapsed', '140.5', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'seek-vulkan-190.22'; Args = @('--tour-elapsed', '190.22', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'pace-finale'; Args = @('--tour-elapsed', '186.8', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-ram'; Args = @('--tour-at', '41.1', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-recoil'; Args = @('--tour-at', '41.16', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-recovery'; Args = @('--tour-at', '41.26', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-detail-jaw'; Args = @('--tour-at', '41.73', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-detail-wing'; Args = @('--tour-at', '41.54', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-wyvern'; Args = @('--tour-at', '41.53', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-heavy-glide'; Args = @('--tour-at', '41.66', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-glide-exit'; Args = @('--tour-at', '42.25', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-vent'; Args = @('--tour-at', '31.5', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-eruption'; Args = @('--tour-at', '32.55', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-spatter'; Args = @('--tour-at', '33.15', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-crater'; Args = @('--tour-at', '33', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-crest'; Args = @('--tour-at', '20.5', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-hairpin'; Args = @('--tour-at', '58.2', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-waterline-gl'; Args = @('--tour-at', '61.95', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-waterline-vk'; Args = @('--tour-at', '61.95', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-ease'; Args = @('--tour-at', '62.5', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-vulkan-64.5'; Args = @('--tour-at', '64.5', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-vulkan-64.92'; Args = @('--tour-at', '64.92', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-vulkan-65.22'; Args = @('--tour-at', '65.22', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-vulkan-68.7'; Args = @('--tour-at', '68.7', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-opengl-64.5'; Args = @('--tour-at', '64.5', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-opengl-64.92'; Args = @('--tour-at', '64.92', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-opengl-65.22'; Args = @('--tour-at', '65.22', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-shoal-opengl-68.7'; Args = @('--tour-at', '68.7', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-school'; Args = @('--tour-at', '64.5', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-vulkan-61.7'; Args = @('--tour-at', '61.7', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-vulkan-61.8'; Args = @('--tour-at', '61.8', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-vulkan-61.85'; Args = @('--tour-at', '61.85', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-vulkan-62.25'; Args = @('--tour-at', '62.25', '--director', '--graphics', 'high', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-opengl-61.7'; Args = @('--tour-at', '61.7', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-opengl-61.8'; Args = @('--tour-at', '61.8', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-opengl-61.85'; Args = @('--tour-at', '61.85', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-dive-opengl-62.25'; Args = @('--tour-at', '62.25', '--director', '--graphics', 'high', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-clearance'; Args = @('--tour-at', '95.85', '--graphics', 'high', '--camera', 'chase', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-entry'; Args = @('--tour-at', '89.5', '--graphics', 'high', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-exit'; Args = @('--tour-at', '94.8', '--graphics', 'high', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-roots'; Args = @('--tour-at', '95.25', '--graphics', 'high', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-drift'; Args = @('--tour-at', '96.1', '--graphics', 'high', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-school'; Args = @('--tour-at', '90.85', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-crossing'; Args = @('--tour-at', '92.8', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-eye'; Args = @('--tour-at', '93.68', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-gallery-eye-vulkan'; Args = @('--tour-at', '93.68', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-hall'; Args = @('--tour-at', '90.5', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-manta'; Args = @('--tour-at', '91.8', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-ore'; Args = @('--tour-at', '95.7', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-break'; Args = @('--tour-at', '95.9', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-geode'; Args = @('--tour-at', '95.25', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-star'; Args = @('--tour-at', '113.5', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-tunnel'; Args = @('--tour-at', '95'); Expect = 0; Shot = $true }
    @{ Name = 'show-reef'; Args = @('--tour-at', '81.2', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-finale'; Args = @('--tour-at', '118', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-finale-pair'; Args = @('--tour-at', '118.95', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-finale-willow'; Args = @('--tour-at', '119.7', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'show-finale-hold'; Args = @('--tour-at', '120', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-opengl-120'; Args = @('--tour-at', '120', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-opengl-121.25'; Args = @('--tour-at', '121.25', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-opengl-122.8'; Args = @('--tour-at', '122.8', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-opengl-124'; Args = @('--tour-at', '124', '--director', '--renderer', 'opengl', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-vulkan-120'; Args = @('--tour-at', '120', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-vulkan-121.25'; Args = @('--tour-at', '121.25', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-vulkan-122.8'; Args = @('--tour-at', '122.8', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'show-curtain-vulkan-124'; Args = @('--tour-at', '124', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'tour-train'; Args = @('--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-world'; Args = @('--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-chase'; Args = @('--camera', 'chase'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-chase-crystal-tunnel'; Args = @('--camera', 'chase', '--u', '18'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-chase-mine-tunnel'; Args = @('--camera', 'chase', '--u', '38'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-chase-bridge'; Args = @('--camera', 'chase', '--u', '48'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-chase-dive'; Args = @('--camera', 'chase', '--u', '3.3'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-top'; Args = @('--camera', 'top'); Expect = 0; Shot = $true }
    @{ Name = 'cameras-fly'; Args = @('--camera', 'fly'); Expect = 0; Shot = $true }
    @{ Name = 'light-off'; Args = @('--light', 'off', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-low'; Args = @('--graphics', 'low', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-medium'; Args = @('--graphics', 'medium', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-classic'; Args = @('--graphics', 'classic', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-classic-dry'; Args = @('--graphics', 'classic', '--water', 'off', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-classic-rain'; Args = @('--graphics', 'classic', '--rain', 'on', '--frames', '20', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-classic-headlight'; Args = @('--graphics', 'classic', '--camera', 'train', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-classic-no-headlight'; Args = @('--graphics', 'classic', '--headlight', 'off', '--camera', 'train', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-low-dry'; Args = @('--graphics', 'low', '--water', 'off', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-shadows-low'; Args = @('--shadows', 'low', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-shadows-ultra'; Args = @('--shadows', 'ultra', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-path-tracing'; Args = @('--renderer', 'vulkan', '--path-tracing', 'on', '--frames', '64', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-rt-indirect'; Args = @('--renderer', 'vulkan', '--ray-light', 'on', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-rt-reflections'; Args = @('--renderer', 'vulkan', '--ray-reflections', 'on', '--rain', 'on', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'light-rt-shadows'; Args = @('--renderer', 'vulkan', '--ray-shadows', 'on', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'garden-wind-gl'; Args = @('--renderer', 'opengl', '--graphics', 'high', '--ray-shadows', 'off', '--ray-reflections', 'off', '--ray-light', 'off', '--fly', '-29.95,9.6,-147.5,145,-49', '--time', '14.9', '--size', '1280x800', '--frames', '4'); Expect = 0; Shot = $true }
    @{ Name = 'garden-wind-vk'; Args = @('--renderer', 'vulkan', '--graphics', 'high', '--ray-shadows', 'off', '--ray-reflections', 'off', '--ray-light', 'off', '--fly', '-29.95,9.6,-147.5,145,-49', '--time', '14.9', '--size', '1280x800', '--frames', '4'); Expect = 0; Shot = $true }
    @{ Name = 'garden-wind-rt'; Args = @('--renderer', 'vulkan', '--graphics', 'high', '--ray-shadows', 'on', '--ray-reflections', 'off', '--ray-light', 'off', '--fly', '-29.95,9.6,-147.5,145,-49', '--time', '14.9', '--size', '1280x800', '--frames', '4'); Expect = 0; Shot = $true }
    @{ Name = 'light-rt-garden-edge'; Args = @('--renderer', 'vulkan', '--graphics', 'ultra', '--ray-shadows', 'on', '--ray-reflections', 'off', '--ray-light', 'off', '--fly', '-29.95,9.6,-147.5,145,-49', '--time', '9', '--size', '1280x800', '--frames', '4'); Expect = 0; Shot = $true }
    @{ Name = 'light-rt-garden'; Args = @('--renderer', 'vulkan', '--graphics', 'ultra', '--ray-shadows', 'on', '--ray-reflections', 'on', '--ray-light', 'on', '--fly', '-30,10,-155,145,-23', '--time', '14', '--frames', '45'); Expect = 0; Shot = $true }
    @{ Name = 'light-rt-garden-dlss'; Args = @('--renderer', 'vulkan', '--graphics', 'ultra', '--ray-shadows', 'on', '--ray-reflections', 'on', '--ray-light', 'on', '--fly', '-30,10,-155,145,-23', '--time', '14', '--frames', '45', '--dlss', 'performance', '--size', '1728x1080'); Expect = 0; Shot = $true }
    @{ Name = 'light-water-reflections-off'; Args = @('--water-reflections', 'off', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-water-reflections-ultra'; Args = @('--water-reflections', 'ultra', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-ssao-ultra'; Args = @('--ssao', 'ultra', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-clouds-off'; Args = @('--clouds', 'off', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-clouds-fast'; Args = @('--clouds', 'fast', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-graphics-ultra'; Args = @('--graphics', 'ultra', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'fg-quality'; Args = @('--renderer','vulkan','--frame-generation','on','--dlss','quality','--graphics','high','--size','1920x1080','--frames','36','--camera','chase','--u','44'); Expect = 0; Shot = $true }
    @{ Name = 'fg-native'; Args = @('--renderer','vulkan','--frame-generation','on','--dlss','off','--graphics','high','--size','1920x1080','--frames','36','--camera','chase','--u','44'); Expect = 0; Shot = $true }
    @{ Name = 'fg-settings'; Args = @('--renderer','vulkan','--frame-generation','on','--dlss','dlaa','--graphics','high','--frames','8','--menu','video-scaling'); Expect = 0; Shot = $true }
    @{ Name = 'fg-multi'; Args = @('--renderer','vulkan','--frame-generation','4x','--dlss','quality','--graphics','high','--size','1920x1080','--frames','36','--camera','chase','--u','44'); Expect = 0; Shot = $true }
    @{ Name = 'fg-multi-settings'; Args = @('--renderer','vulkan','--frame-generation','6x','--dlss','dlaa','--graphics','high','--frames','8','--menu','video-scaling'); Expect = 0; Shot = $true }
    @{ Name = 'fg-invalid'; Args = @('--frame-generation','7x'); Expect = 2; Shot = $true }
    @{ Name = 'dlss-settings'; Args = @('--renderer', 'vulkan', '--dlss', 'quality', '--graphics', 'high', '--frames', '8', '--menu', 'video-scaling'); Expect = 0; Shot = $true }
    @{ Name = 'dlss-motion-land'; Args = @('--renderer','vulkan','--dlss','quality','--graphics','high','--frames','18','--fly','-22,161,256,0,0'); Expect = 0; Shot = $true }
    @{ Name = 'dlss-motion-reef'; Args = @('--renderer','vulkan','--dlss','dlaa','--graphics','high','--frames','18','--tour-at','81.5','--director'); Expect = 0; Shot = $true }
    @{ Name = 'dlss-quality'; Args = @('--renderer', 'vulkan', '--dlss', 'quality', '--graphics', 'high', '--frames', '32', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'dlss-dlaa'; Args = @('--renderer', 'vulkan', '--dlss', 'dlaa', '--graphics', 'high', '--frames', '32', '--camera', 'chase', '--u', '44'); Expect = 0; Shot = $true }
    @{ Name = 'dlss-invalid'; Args = @('--dlss', 'turbo'); Expect = 2; Shot = $true }
    @{ Name = 'light-render-scale-50'; Args = @('--render-scale', '50', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'demo-pause'; Args = @('--menu', 'pause', '--camera', 'chase'); Expect = 0; Shot = $true }
    @{ Name = 'light-video-settings'; Args = @('--menu', 'video'); Expect = 0; Shot = $true }
    @{ Name = 'light-video-small'; Args = @('--menu', 'video', '--size', '480x240'); Expect = 0; Shot = $true }
    @{ Name = 'light-video-light'; Args = @('--menu', 'video-light'); Expect = 0; Shot = $true }
    @{ Name = 'light-video-water'; Args = @('--menu', 'video-water'); Expect = 0; Shot = $true }
    @{ Name = 'light-video-scaling'; Args = @('--menu', 'video-scaling'); Expect = 0; Shot = $true }
    @{ Name = 'light-video-rays'; Args = @('--menu', 'video-rays', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'light-night'; Args = @('--time', '22', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-rain'; Args = @('--rain', 'on', '--frames', '20'); Expect = 0; Shot = $true }
    @{ Name = 'light-rain-particles-minimal'; Args = @('--rain', 'on', '--frames', '20', '--particles', 'minimal'); Expect = 0; Shot = $true }
    @{ Name = 'light-rain-reflections-medium'; Args = @('--rain', 'on', '--frames', '20', '--water-reflections', 'medium'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-afternoon'; Args = @('--time', '16.8', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-sea-glitter'; Args = @('--time', '6.8', '--u', '22', '--camera', 'chase'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-sunset'; Args = @('--time', '18.02', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-dusk'; Args = @('--time', '18.5', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-twilight'; Args = @('--time', '18.7', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-night'; Args = @('--time', '21', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-rain-night'; Args = @('--time', '21', '--rain', 'on', '--frames', '20', '--camera', 'world'); Expect = 0; Shot = $true }
    # High over the sea west of the island at 15:00 (the sun 38 degrees up,
    # bearing 240): straight down, at the sun's glint, and out to the horizon.
    @{ Name = 'light-sky-aerial-down'; Args = @('--fly', '-700,600,500,240,-89', '--time', '15'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-aerial-glint'; Args = @('--fly', '-700,600,500,240,-38', '--time', '15'); Expect = 0; Shot = $true }
    @{ Name = 'light-sky-aerial-horizon'; Args = @('--fly', '-700,600,500,240,-10', '--time', '15'); Expect = 0; Shot = $true }
    # towards the sun, where the god rays are drawn: the sea and the glint reach the horizon
    @{ Name = 'light-sky-aerial-sunward'; Args = @('--fly', '0,600,0,262,-10', '--time', '16.6'); Expect = 0; Shot = $true }
    # Water off, from far out across the island: the haze still there.
    @{ Name = 'light-sky-aerial-dry'; Args = @('--fly', '-900,120,900,45,-6', '--time', '15', '--water', 'off'); Expect = 0; Shot = $true }
    @{ Name = 'light-materials-sky'; Args = @('--materials', 'sky', '--u', '48', '--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'light-materials-off'; Args = @('--materials', 'off', '--u', '48', '--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'light-materials-tunnel'; Args = @('--u', '60', '--camera', 'chase', '--time', '12'); Expect = 0; Shot = $true }
    @{ Name = 'light-style-toon'; Args = @('--renderer', 'opengl', '--style', 'toon', '--u', '22', '--camera', 'chase', '--time', '12'); Expect = 0; Shot = $true }
    @{ Name = 'light-style-sketch'; Args = @('--renderer', 'opengl', '--style', 'sketch', '--u', '22', '--camera', 'chase', '--time', '12'); Expect = 0; Shot = $true }
    @{ Name = 'light-style-painterly'; Args = @('--renderer', 'opengl', '--style', 'painterly', '--u', '22', '--camera', 'chase', '--time', '12'); Expect = 0; Shot = $true }
    @{ Name = 'world-waves-heightmap'; Args = @('--waves', 'heightmap', '--u', '2', '--camera', 'chase'); Expect = 0; Shot = $true }
    @{ Name = 'world-water-sky'; Args = @('--reflect', 'sky', '--u', '22', '--camera', 'chase', '--time', '12'); Expect = 0; Shot = $true }
    @{ Name = 'world-waves-equation'; Args = @('--waves', 'equation', '--u', '2.2', '--camera', 'chase', '--frames', '30'); Expect = 0; Shot = $true }
    @{ Name = 'world-waves-gerstner'; Args = @('--waves', 'gerstner', '--u', '22', '--camera', 'chase', '--time', '15'); Expect = 0; Shot = $true }
    @{ Name = 'world-waves-blend'; Args = @('--waves', 'blend', '--u', '22', '--camera', 'chase', '--time', '15', '--rain', 'on', '--frames', '60'); Expect = 0; Shot = $true }
    @{ Name = 'world-flat'; Args = @('--scenery', 'off', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'caustics-sand'; Args = @('--u', '10', '--camera', 'train', '--time', '12', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'caustics-light'; Args = @('--u', '10.6', '--camera', 'chase', '--time', '11', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'world-underwater'; Args = @('--u', '10', '--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'world-underwater-fast'; Args = @('--underwater', 'fast', '--u', '10', '--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'world-underwater-particles-minimal'; Args = @('--particles', 'minimal', '--u', '10', '--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'world-reef-heights'; Args = @('--u', '4.5', '--camera', 'chase', '--time', '12'); Expect = 0; Shot = $true }
    @{ Name = 'track-rails-day'; Args = @('--tour-at', '4.55', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'track-rails-glare'; Args = @('--tour-at', '51.15', '--director', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'track-rails-glare-vulkan'; Args = @('--tour-at', '51.15', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'track-rails-sunset'; Args = @('--tour-at', '107', '--director', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'bay-reflection-night'; Args = @('--tour-at', '112.3', '--director', '--renderer', 'vulkan', '--graphics', 'high'); Expect = 0; Shot = $true }
    @{ Name = 'track-rails-close'; Args = @('--u', '48', '--camera', 'train'); Expect = 0; Shot = $true }
    @{ Name = 'track-smooth-train'; Args = @('--u', '30', '--camera', 'chase', '--smooth-train', '2', '--renderer', 'opengl'); Expect = 0; Shot = $true }
    @{ Name = 'track-smooth-train-vulkan'; Args = @('--u', '30', '--camera', 'chase', '--smooth-train', '3', '--cage', 'on', '--renderer', 'vulkan'); Expect = 0; Shot = $true }
    @{ Name = 'world-trestles-night'; Args = @('--u', '22', '--camera', 'chase', '--time', '21'); Expect = 0; Shot = $true }
    @{ Name = 'world-trestles-flowers'; Args = @('--renderer', 'vulkan', '--graphics', 'ultra', '--ray-shadows', 'on', '--ray-light', 'on', '--ray-reflections', 'on', '--fly', '88.25,8.73,-48.04,50.43,-15.64', '--time', '14', '--size', '1280x800', '--frames', '18'); Expect = 0; Shot = $true }
    @{ Name = 'world-forest-night'; Args = @('--u', '56', '--camera', 'chase', '--time', '21'); Expect = 0; Shot = $true }
    @{ Name = 'world-reef-night'; Args = @('--u', '48', '--camera', 'chase', '--time', '22'); Expect = 0; Shot = $true }
    @{ Name = 'world-sea-kelp'; Args = @('--u', '8', '--camera', 'chase', '--time', '10'); Expect = 0; Shot = $true }
    @{ Name = 'track-sample'; Args = @('--track', '{sample-track}', '--scenery', 'off', '--camera', 'world'); Expect = 0; Shot = $true }
    @{ Name = 'track-bad-count'; Args = @('--track', '{bad-track}'); Expect = 1; Shot = $true }
    @{ Name = 'track-missing'; Args = @('--track', '{missing-track}'); Expect = 1; Shot = $true }
    @{ Name = 'pack-missing'; Args = @('--pack', '{missing-track}'); Expect = 1; Shot = $true }
    @{ Name = 'usage-unknown'; Args = @('--frobnicate'); Expect = 2 }
    @{ Name = 'usage-bad-camera'; Args = @('--camera', 'side'); Expect = 2 }
)

# Fixed scenes for `benchmark -Name <name>`, so the numbers before and after a
# change are measured the same way (more -AppArgs go after these).
# island-chase: the Chase camera behind the train running down the island's
# east side towards the sea, Graphics: High (shadows, bloom, SSAO) with the
# water and its reflection, 15:00, 1475 x 900.
$Benchmarks = @{
    'fg-4x-validation' = @('--renderer','vulkan','--graphics','high','--camera','chase','--u','44',
        '--dlss','quality','--frame-generation','4x','--size','1920x1080','--frames','180')
    'ride-track' = @('--camera', 'train', '--u', '32', '--time', '12', '--frames', '360',
        '--renderer', 'vulkan', '--graphics', 'high', '--size', '1920x1080')
    'island-chase' = @('--camera', 'chase', '--u', '44', '--time', '15', '--size', '1475x900',
        '--graphics', 'high', '--water', 'on', '--rain', 'off', '--waves', 'gerstner')
}

function Find-Program {
    if ($Exe) {
        if (!(Test-Path -LiteralPath $Exe -PathType Leaf)) { throw "No program at $Exe" }
        return (Resolve-Path -LiteralPath $Exe).Path
    }
    $name = if ($IsWindows) { 'RollerCoasters.exe' } else { 'RollerCoasters' }
    $candidates = @(
        "out/build/windows/$Config/$name", "out/build/clang/$Config/$name",
        "out/build/vs/$Config/$name", "out/package/$Config/$name", "out/package/clang/$Config/$name") |
        ForEach-Object { Join-Path $ProjectRoot $_ } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
        Sort-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc } -Descending
    if (!$candidates) {
        throw "No $Config build of RollerCoasters under out/. Build it with: pwsh -File scripts/check.ps1 -Stage build -Config $Config"
    }
    return @($candidates)[0]
}

# Track files for the scenarios, written fresh into out/verify/fixtures.
function Initialize-Fixtures {
    $fixtures = Join-Path $VerifyDir 'fixtures'
    New-Item -ItemType Directory -Force -Path $fixtures | Out-Null
    $sample = Join-Path $fixtures 'sample.txt'
    Set-Content -LiteralPath $sample -Value "6`n-40 5 -40`n40 5 -40`n60 15 0`n40 5 40`n-40 5 40`n-60 10 0" -NoNewline
    $bad = Join-Path $fixtures 'bad-count.txt'
    Set-Content -LiteralPath $bad -Value "3`n0 0 0`n1 0 0`n2 0 0" -NoNewline
    return @{
        'sample-track'  = $sample
        'bad-track'     = $bad
        'missing-track' = (Join-Path $fixtures 'does-not-exist.txt')
    }
}

function Expand-Arguments([string[]] $arguments, [hashtable] $fixtures) {
    return @($arguments | ForEach-Object {
            if ($_ -match '^\{(.+)\}$') { $fixtures[$Matches[1]] } else { $_ }
        })
}

# Apply the local review pack only to screenshots. Explicit pack tests win.
function Find-ReviewPack([string] $program) {
    if ($BuiltIn) { return '' }
    if ($ReviewPack) { return (Resolve-Path -LiteralPath $ReviewPack -ErrorAction Stop).Path }
    $file = 'texturepacks/Classic Faithful 32x - java-snapshot.zip'
    foreach ($root in @((Split-Path -Parent $program), "$ProjectRoot/data", "$ProjectRoot/out/build/vs/Debug")) {
        $candidate = Join-Path $root $file
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    return ''
}

# Runs the program once; returns the exit code and keeps its output in a log.
function Invoke-Program([string] $program, [string[]] $arguments, [string] $logName) {
    New-Item -ItemType Directory -Force -Path $VerifyDir | Out-Null
    if ($arguments -contains '--screenshot' -and $arguments -notcontains '--pack') {
        $packPath = Find-ReviewPack $program
        if ($packPath) { $arguments += @('--pack', $packPath) }
    }
    $log = Join-Path $VerifyDir "$logName.log"
    Write-Host "+ $program $($arguments -join ' ')"
    # Through the pipe: PowerShell does not wait for a windowed program whose
    # output only goes to a file, and then has no exit code either.
    & $program @arguments 2>&1 | Out-File -LiteralPath $log
    $code = $LASTEXITCODE
    Get-Content -LiteralPath $log | ForEach-Object { Write-Host "  $_" }
    if ($env:ROLLERCOASTERS_VULKAN_VALIDATION -eq '1' -and
        (Select-String -LiteralPath $log -SimpleMatch 'Vulkan validation error:' -Quiet)) {
        throw "Vulkan validation failed. See $log"
    }
    return $code
}

# Unlike screenshots, this must actually generate frames on a foreground display.
function Invoke-GenerationCheck([string] $program, [string[]] $arguments) {
    $previous = @{}
    try {
        foreach ($key in 'ROLLERCOASTERS_VISIBLE_BENCHMARK', 'ROLLERCOASTERS_VULKAN_VALIDATION', 'VK_LAYER_VALIDATE_SYNC') {
            $previous[$key] = [Environment]::GetEnvironmentVariable($key)
            [Environment]::SetEnvironmentVariable($key, '1')
        }
        $code = Invoke-Program $program $arguments $Name
    } finally {
        foreach ($key in $previous.Keys) {
            [Environment]::SetEnvironmentVariable($key, $previous[$key])
        }
    }
    if ($code -ne 0) { return $code }
    $log = Join-Path $VerifyDir "$Name.log"
    $output = Get-Content -LiteralPath $log -Raw
    foreach ($required in @('Benchmark focus: yes', 'Frame Generation configured: 4x', 'DLSS active (mode 2)',
                            'Vulkan validation summary: 0 errors, 0 warnings')) {
        if (!$output.Contains($required)) { throw "Missing '$required'. See $log" }
    }
    if ($output -notmatch 'FG sync: [1-9]\d* presents via per-image semaphores' -or
        $output -notmatch 'FG sync: [1-9]\d* initial layouts, [1-9]\d* transfer dependencies, [1-9]\d* buffer fills') {
        throw "The Streamline synchronization layer did not cover the expected operations. See $log"
    }
    if ($output -notmatch 'Frame Generation session: (\d+) rendered, (\d+) presented') {
        throw "No Frame Generation session. See $log"
    }
    $rendered = [int]$Matches[1]
    $presented = [int]$Matches[2]
    # Allow the driver to skip interpolation during warmup and occasional slow frames.
    if ($rendered -lt 180 -or $presented -lt 3.8 * $rendered -or $presented -gt 4 * $rendered) {
        throw "Expected approximately 4x over at least 180 frames. See $log"
    }
    Write-Host ('PASS 4x Frame Generation ({0:F2}x), Vulkan validation clean' -f ($presented / $rendered))
    return 0
}

function Invoke-Scenario([string] $program, [hashtable] $scenario, [hashtable] $fixtures) {
    $arguments = Expand-Arguments $scenario.Args $fixtures
    $png = $null
    if ($scenario.ContainsKey('Shot') -and $scenario.Shot) {
        $png = Join-Path $VerifyDir "$($scenario.Name).png"
        Remove-Item -LiteralPath $png -ErrorAction SilentlyContinue
        $arguments = @('--screenshot', $png) + $arguments
    }
    $code = Invoke-Program $program $arguments $scenario.Name
    $ok = $code -eq $scenario.Expect
    # a passing screenshot must have left its picture; a failing one must not
    # have left a picture that could be mistaken for evidence
    if ($ok -and $png) {
        $exists = Test-Path -LiteralPath $png
        $ok = if ($scenario.Expect -eq 0) { $exists } else { !$exists }
    }
    return [pscustomobject]@{
        Scenario = $scenario.Name
        Expected = $scenario.Expect
        Exit     = $code
        Result   = if ($ok) { 'PASS' } else { 'FAIL' }
        Evidence = if ($png -and (Test-Path -LiteralPath $png)) { [IO.Path]::GetRelativePath($ProjectRoot, $png) } else { '' }
    }
}

function Stop-Started {
    if (Test-Path -LiteralPath $PidFile) {
        $id = [int] (Get-Content -LiteralPath $PidFile -Raw)
        Get-Process -Id $id -ErrorAction SilentlyContinue | Stop-Process -Force
        Remove-Item -LiteralPath $PidFile
        Write-Host "Stopped RollerCoasters (process $id)"
    }
}

switch ($Command) {
    'list' {
        $Scenarios | ForEach-Object { '{0,-20} exit {1}  {2}' -f $_.Name, $_.Expect, ($_.Args -join ' ') }
        $Benchmarks.GetEnumerator() | Sort-Object Key | ForEach-Object { '{0,-20} benchmark  {1}' -f $_.Key, ($_.Value -join ' ') }
    }
    'doctor' {
        exit (Invoke-Program (Find-Program) (@('--doctor') + $AppArgs) 'doctor')
    }
    'screenshot' {
        $png = Join-Path $VerifyDir "$Name.png"
        $code = Invoke-Program (Find-Program) (@('--screenshot', $png) + $AppArgs) $Name
        if ($code -eq 0) { Write-Host "Evidence: $([IO.Path]::GetRelativePath($ProjectRoot, $png))" }
        exit $code
    }
    'benchmark' {
        # where each frame's time goes, with the train running and no vsync
        $report = Join-Path $VerifyDir "$Name.txt"
        Remove-Item -LiteralPath $report -ErrorAction SilentlyContinue
        $scene = if ($Benchmarks.ContainsKey($Name)) { @($Benchmarks[$Name]) } else { @() }
        $arguments = @('--benchmark', $report) + $scene + $AppArgs
        if ($Name -eq 'fg-4x-validation') {
            $code = Invoke-GenerationCheck (Find-Program) $arguments
        } else {
            $code = Invoke-Program (Find-Program) $arguments $Name
        }
        if ($code -eq 0) { Write-Host "Report: $([IO.Path]::GetRelativePath($ProjectRoot, $report))" }
        exit $code
    }
    'smoke' {
        $program = Find-Program
        $fixtures = Initialize-Fixtures
        $selected = @($Scenarios | Where-Object { !$Only -or $_.Name -eq $Only -or $_.Name -like "$Only-*" })
        if (!$selected) { throw "No scenario matches '$Only'; see: pwsh -File scripts/control-app.ps1 list" }
        $results = @($selected | ForEach-Object { Invoke-Scenario $program $_ $fixtures })
        $table = $results | Format-Table -AutoSize | Out-String -Width 200
        Write-Host $table
        $summary = Join-Path $VerifyDir 'smoke.txt'
        @("program: $program", "date: $((Get-Date).ToString('u'))", $table) | Set-Content -LiteralPath $summary
        Write-Host "Summary: $([IO.Path]::GetRelativePath($ProjectRoot, $summary))"
        if ($results | Where-Object Result -eq 'FAIL') { exit 1 }
        exit 0
    }
    'start' {
        Stop-Started
        New-Item -ItemType Directory -Force -Path $VerifyDir | Out-Null
        $process = Start-Process -FilePath (Find-Program) -ArgumentList $AppArgs -PassThru
        Set-Content -LiteralPath $PidFile -Value $process.Id
        Write-Host "Started RollerCoasters (process $($process.Id)); stop it with: pwsh -File scripts/control-app.ps1 stop"
    }
    'stop' { Stop-Started }
    'clean' {
        Stop-Started
        if (Test-Path -LiteralPath $VerifyDir) { Remove-Item -LiteralPath $VerifyDir -Recurse -Force }
        Write-Host 'Removed out/verify'
    }
}
