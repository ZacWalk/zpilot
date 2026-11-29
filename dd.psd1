@{
    schema = 1
    project = @{
        name = 'zpilot'
        type = 'gui'
        'default-target' = 'app'
    }
    dependencies = @{ owner = 'dd' }
    requirements = @{
        tools = @{
            python = @{ minimum = '3.9.0' }
        }
    }
    build = @{
        'x64-windows' = @{
            debug = 'debug'
            release = 'release'
        }
        'x64-linux' = @{
            debug = 'linux-debug'
            release = 'linux-release'
        }
    }
    targets = @(
        @{
            id = 'app'
            kind = 'gui'
            'cmake-target' = 'zpilot'
            'test-label' = 'zpilot'
            'debug-path' = 'build/debug/zpilot{exe}'
            'release-path' = 'build/release/zpilot{exe}'
            platforms = @('x64-windows')
        }
    )
}
