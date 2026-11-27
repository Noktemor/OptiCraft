# OptiCraft 0.13.1 — Stage 167: Vulkan Village Reader Snapshots

## Сделано

- `Gpu_Village_Tile_Submissions::Coordinator`: отдельные `begin_reader` / `submit_reader` /
  `complete_reader` / `cancel_reader`. Публикация снимка — отсортированный
  массив метаданных `(chunk_z, chunk_x)` со ссылками на физические слоты атласа.
- Сериализация producer и reader на одной очереди; во время активного
  read lease запрещены новые GPU pack и LRU-переиспользование занятых слотов.
- `VulkanVillageTileRuntime`: host-visible когерентный буфер копии каталога,
  `ReaderView` с GPU-адресами двух SSBO и `tile_count`/`atlas_capacity`,
  барьеры HOST_WRITE->COMPUTE_READ и COMPUTE_WRITE->COMPUTE_READ.
- `VulkanColumnMaterialRuntime`: доступ к каталогу и read lease через единый
  счётчик fence epoch. Producer и reader имеют раздельные пути completion:
  ошибочный вызов producer completion не закрывает reader lease.
- Отмена допускается только ДО реальной отправки GPU-чтения. Если очередь
  успешно приняла чтение, снять lease можно только после подтверждения fence.
- При нехватке данных reader не создаётся. Старый CPU Worldgen не меняется.

## Протестировано

- Standalone Release CTest: **16/16 PASS**.
- Новый `test_vulkan_stage167_reader.cpp`: 4000 читательских lease,
  сортировка каталога, блокировка producer, корректный epoch, отмена.
- ASan+UBSan для нового теста: PASS.
- Vulkan fake-driver recorder: чтение метаданных из настоящего
  `VulkanDeviceBuffer`, два барьера, попытки записи во время чтения,
  неверный epoch, завершение и отмена: PASS.
- Mesa/EGL: Stage157, 158, 160, 161, 162, 163, 164, 165 — PASS.
- Проверена структура `Stone`/`Cobblestone` в `blocks.json`,
  `blocks.ocb`, JSON/OCB манифеста атласа и самом PNG. Их ID и UV
  различаются; оба бинарных файла семантически совпадают с JSON.

## Осталось

- Написать и подключить игровой Vulkan command recorder, который использует
  `ReaderView` для реальных `worldgen_village_sites_sample.comp` и
  `worldgen_village_layout_sample.comp`.
- Подать результаты в Stage163 compact/indirect и Stage157 GPU Overlay;
  отказаться от CPU fallback можно только после полного сравнения данных.
- Реальная игровая Vulkan-сборка, validation layers, аппаратные iGPU/RTX тесты.
- Гидрологический граф остаётся CPU-owned. Метаданные reader хранятся на CPU,
  но **сам рельеф/реки на CPU не копируются**.

## Диагностика камня

- World_Generator и Vulkan material worldgen используют `Block_Types::Stone=5`.
- `Block_Types::Cobblestone=3` — другой блок, не подменяющий камень в базовой генерации.
- И в JSON, и в бинарных `.ocb`: Stone использует спрайт `stone` из
  `assets/texture/texture_atlas.png`, координаты 16,0,16,16.
  Cobblestone использует 32,0,16,16.
- Фактическая пиксельная графика спрайта `stone` имеет выраженный
  булыжный/неровный рисунок, несмотря на правильный блок ID 5.
  Поэтому причина визуального сходства, вероятнее всего, **арт тайла**.
  Текстуры автоматически не заменялись: это изменит стиль игры.
- Ранее сохранённые чанки и локально изменённые ассеты на машине игрока
  не проверялись.
