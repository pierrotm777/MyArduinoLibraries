# 0.2.1

Optional NVS partition label in the constructor. The existing one-argument
constructor keeps using `nvs` and the stored format is unchanged. Example:

```cpp
ConfigStore mini("mini_ls");          // unchanged, default nvs
ConfigStore light("RCULCFG", "nvs_user");
```
