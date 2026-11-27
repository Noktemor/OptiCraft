# OptiCraft 0.13.1 — Stage 202–204: certified GPU village → CPU promotion

## Сделано

### Stage 202 — рабочая интеграция с игровым scheduler
- `OwnedChunkPromotionScheduler::pump` теперь принимает необязательный `CertifiedCommit` с результатами `NotApplicable / Committed / Rejected`. Вызов происходит **после завершения точного frame fence**, получения `takeOwnedReadback` и проверки quiescence.
- `OwnedWorldRuntime::pumpOwnership` связывает этот путь с существующим `commitCertifiedVillagePromotion`. Система **не создаёт второе владение чанком**: использует тот же CPU promotion ticket, GPU ownership token, CPU pool и обычный `Chunk_Manager::register_arrived_chunk`.
- При подтверждённом совпадении 24 576 слов готовой деревни с CPU-эталоном, актуальном claim и совпадающем источнике, проверенный результат впервые может **стать CPU-чанком ближней зоны**.
- CPU-путь восстанавливает skylight и запускает стандартные обновления block light, источников света, жидкостей, мешей и сохранения изменённого чанка. Дальняя GPU-only публикация здесь не меняется.

### Stage 203 — удержание двух проверяемых снимков
- Оригинальный GPU-снимок сохраняется сильной ссылкой во время асинхронного GPU Overlay и затем — пока подтверждённая деревня ожидает promotion.
- Валидация перед commit включает `sourceTicket`, отличный `targetTicket`, claim, seed/dimension/world epoch, координаты, GPU-устройство, независимый CPU readback proof и актуальность stream readback.
- Для ожидающего CPU promotion разрешён статус `Promoting` исходного GPU-чанка (ранее такой статус ошибочно сбрасывал сертификат между записью и завершением readback).
- При любой потере claim, смене мира или событии изменения источника/halo сертификат и ссылки отзываются. Если в это время уже выполняется promotion readback, одноразовая запись об отзыве принудительно отменяет **именно эту** попытку, не позволяя подменить результат старыми raw-блоками.

### Stage 204 — отказоустойчивый fallback и проверки
- `Rejected` всегда отменяет **текущую** транзакцию и не допускает silent fallback к исходному GPU-чанку на той же операции.
- Если данные стали недействительными, сертификат сбрасывается; штатная CPU promotion может продолжить в следующем проходе. Временная ошибка CPU pool/commit допускает не более трёх попыток на свежих readback; бесконечной блокировки нет.
- Успешный commit явно освобождает удерживаемые proof/source/target ссылки и завершает их lifecycle.

## Протестировано
- `tools/tests/test_vulkan_stage61_promotion_commit.py`: production `OwnedChunkPromotionScheduler`, `OwnedWorldRuntime`, реальная резервная и commit-логика `Chunk_Manager` с test double GPU. Проверены `Rejected`, отмена, fenced readback, успешная CPU-реконструкция **из target, не source**, CPU skylight, retirement, освобождение claim; все старые тесты promotion/persistence прошли под UBSan.
- `test_vulkan_stage192_publication_transaction.cpp`, `test_vulkan_stage195_source_validity.cpp`, `test_vulkan_stage199_readback_proof.cpp`, `test_vulkan_stage190_change_plan.cpp` — отдельные C++/UBSan проверки прошли.
- Реальные Mesa/EGL GPU-регрессии Stage 160–165, 163, 171, 174–175, 181 прошли; Stage 163: 618 деревень, Stage 171: 86 849 упорядоченных команд.
- В этом окружении полноценная CMake конфигурация заблокирована отсутствующими dev-пакетами OpenGL (в частности, `OPENGL_opengl_LIBRARY`, `OPENGL_glx_LIBRARY`, `OPENGL_INCLUDE_DIR`). Это **не** проверка настоящего Vulkan-драйвера на RTX 4060/iGPU.

## Осталось
- Пройти реальный аппаратный Vulkan-путь в игре: генерация → CPU parity → near-zone promotion → освещение/мешинг → запись региона → закрытие/повторная загрузка → сравнение результата. Выполнить длительный полёт со сменой измерений и отказами GPU.
- Дальнюю **GPU-only** публикацию структур/чанков и её собственные транзакционные receipts (свет, соседние меши, persistence) ещё нельзя считать готовыми. Здесь автоматически подключена **только ближняя CPU-zone** через существующий Chunk_Manager.
- При отсутствии актуального подтверждённого снимка действует прежний стандартный near-zone promotion. Специальный GPU-путь не блокирует обычный игровой streaming.
