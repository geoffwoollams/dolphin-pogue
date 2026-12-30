/* Where a Wii title starts, before there are any addresses but the memory's own */
    .section .start, "ax"
    .globl stub
stub:
    li 0, 0
    lis 3, 0x8000
    ori 3, 3, 0x1FFF
    li 4, 2
    isync
    mtspr 529, 4
    mtspr 528, 3
    mtspr 537, 4
    mtspr 536, 3
    lis 3, 0xC000
    ori 3, 3, 0x1FFF
    li 4, 0x2A
    mtspr 539, 4
    mtspr 538, 3
    mtspr 530, 0
    mtspr 532, 0
    mtspr 534, 0
    mtspr 540, 0
    mtspr 542, 0
    isync
    lis 3, 0x8000
    ori 3, 3, 0x4000
    mtspr 26, 3
    li 3, 0x30
    mtspr 27, 3
    rfi
