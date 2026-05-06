# Debug with GUI over X

- Start VcXsrv Windows X Server
- In PowerShell start:

```
$env:DISPLAY = "127.0.0.1:0.0"
ssh -vvv -Y -T envox@bb3plus "tail -f /dev/null"
```

- (Optionally?) In Terminal in VSCode start:

```
ss -ltn | grep ':6010'
xauth -f /home/envox/.Xauthority list
```

- Start Debugger in VSCode