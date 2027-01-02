<script setup>
import TownMark from './TownMark.vue'

defineProps({
  skin: { type: String, default: 'obsidian' },
  place: { type: String, required: true }
})
</script>

<template>
  <TownMark v-if="place === 'brand' && skin !== 'obsidian'" :skin="skin" class="sk-decor town-logo" />
  <template v-else-if="place === 'titlebar'">
    <TownMark v-if="['doraemon', 'kabutack', 'flight'].includes(skin)" :skin="skin" class="town-hanger" />
    <!-- orange: gilded Chinese cloud scroll trim -->
    <svg v-else-if="skin === 'orange'" class="sk-tb-orange" viewBox="0 0 320 10" preserveAspectRatio="none" fill="none" aria-hidden="true">
      <path d="M0 7H120C128 7 132 2 140 2C148 2 152 7 160 7C168 7 172 2 180 2C188 2 192 7 200 7H320" stroke="#eab308" stroke-width="2" />
    </svg>

    <!-- cyber: HUD coordinate ruler ticks -->
    <div v-else-if="skin === 'cyber'" class="sk-tb-cyber" aria-hidden="true">
      <span class="sk-hud-code">SYS // HUD-11</span>
      <svg class="sk-hud-ticks" viewBox="0 0 200 10" preserveAspectRatio="none" fill="none">
        <path d="M0 9H200M10 9V4M25 9V6M40 9V3M55 9V6M70 9V4M85 9V6M100 9V1M115 9V6M130 9V4M145 9V6M160 9V3M175 9V6M190 9V4" stroke="currentColor" stroke-width="1" />
      </svg>
    </div>

    <!-- aurora: iridescent refraction bar -->
    <div v-else-if="skin === 'aurora'" class="sk-tb-aurora" aria-hidden="true"></div>

    <!-- stitch: tropical wave border -->
    <svg v-else-if="skin === 'stitch'" class="sk-tb-stitch" viewBox="0 0 240 8" preserveAspectRatio="none" fill="none" aria-hidden="true">
      <path d="M0 4Q15 0 30 4T60 4T90 4T120 4T150 4T180 4T210 4T240 4" stroke="currentColor" stroke-width="2" stroke-linecap="round" />
    </svg>
  </template>

  <!-- ═══════════════ STAGE AMBIENT CORNER DECOR ═══════════════ -->
  <template v-else-if="place === 'stage'">
    <div v-if="skin !== 'obsidian'" class="sk-stage-layer" :class="'sk-stage-' + skin" aria-hidden="true">
      <!-- pop3d: playful 3D toy shapes -->
      <template v-if="skin === 'pop3d'">
        <svg class="sk-st-tr" viewBox="0 0 180 140" fill="none">
          <rect x="92" y="20" width="54" height="54" rx="14" transform="rotate(14 92 20)" fill="#ffb800" fill-opacity="0.24" stroke="#ff5c4d" stroke-opacity="0.35" stroke-width="3" />
          <circle cx="52" cy="76" r="22" fill="#3b49df" fill-opacity="0.16" stroke="#3b49df" stroke-opacity="0.28" stroke-width="3" />
          <path d="M142 96L147 108L159 113L147 118L142 130L137 118L125 113L137 108L142 96Z" fill="#ff5c4d" fill-opacity="0.28" />
        </svg>
      </template>

      <!-- cyber: tactical corner brackets & reticle -->
      <template v-else-if="skin === 'cyber'">
        <svg class="sk-st-tr" viewBox="0 0 180 140" fill="none">
          <path d="M120 14H166V60" stroke="currentColor" stroke-width="2" />
          <path d="M132 22H158V48" stroke="#ff7a00" stroke-width="1.2" opacity="0.7" />
          <circle cx="136" cy="54" r="18" stroke="currentColor" stroke-width="1" stroke-dasharray="4 4" opacity="0.45" />
          <path d="M136 30V78M112 54H160" stroke="currentColor" stroke-width="0.9" opacity="0.35" />
        </svg>
        <svg class="sk-st-bl" viewBox="0 0 180 120" fill="none">
          <path d="M14 58V106H64" stroke="currentColor" stroke-width="2" />
          <path d="M22 72V98H48" stroke="#ff7a00" stroke-width="1.2" opacity="0.7" />
        </svg>
      </template>

      <template v-else-if="['kabutack', 'flight', 'doraemon', 'stitch'].includes(skin)">
        <TownMark :skin="skin" class="sk-st-tr town-watermark" />
      </template>
      <!-- orange: Chinese ink cloud scrolls & golden sword gleam -->
      <template v-else-if="skin === 'orange'">
        <svg class="sk-st-tr sk-cloud-float" viewBox="0 0 220 140" fill="none">
          <path d="M74 62C64 62 58 54 64 46C68 38 82 36 90 42C98 30 120 30 128 42C140 38 154 46 150 56C158 60 154 68 142 68H74Z" fill="#f97316" fill-opacity="0.12" stroke="#eab308" stroke-opacity="0.35" stroke-width="2" />
          <path d="M112 96L176 28" stroke="#eab308" stroke-opacity="0.26" stroke-width="3" stroke-linecap="round" />
        </svg>
        <svg class="sk-st-bl" viewBox="0 0 240 120" fill="none">
          <path d="M10 108C48 82 110 86 154 112" stroke="#f97316" stroke-opacity="0.22" stroke-width="3" stroke-linecap="round" />
          <path d="M22 114C66 92 124 96 172 118" stroke="#22c55e" stroke-opacity="0.18" stroke-width="2" stroke-linecap="round" />
        </svg>
      </template>

      <!-- pleasant: snow-white sky clouds & soft blue horizon arcs (zero green!) -->
      <template v-else-if="skin === 'pleasant'">
        <svg class="sk-st-tr sk-cloud-float" viewBox="0 0 240 130" fill="none">
          <path d="M74 68C64 68 58 60 62 51C59 40 70 30 82 34C88 22 108 21 116 33C129 29 142 40 138 52C146 57 143 68 131 68H74Z" fill="#ffffff" fill-opacity="0.58" stroke="#38bdf8" stroke-opacity="0.34" stroke-width="2" />
          <path d="M148 96C141 96 137 90 140 84C138 77 146 70 154 73C159 65 172 64 178 72C187 70 195 77 192 85C198 89 195 96 187 96H148Z" fill="#ffffff" fill-opacity="0.45" stroke="#0ea5e9" stroke-opacity="0.28" stroke-width="1.8" />
        </svg>
        <svg class="sk-st-bl" viewBox="0 0 360 150" fill="none">
          <path d="M0 150V102C72 68 166 70 246 108C288 126 326 132 360 128V150H0Z" fill="#38bdf8" fill-opacity="0.12" />
          <path d="M0 150V122C94 94 196 100 288 138C312 146 338 148 360 146V150H0Z" fill="#0ea5e9" fill-opacity="0.10" />
        </svg>
      </template>

      <!-- lazy: dreamy custard clouds & floating Zzz -->
      <template v-else-if="skin === 'lazy'">
        <svg class="sk-st-tr sk-cloud-float" viewBox="0 0 220 140" fill="none">
          <path d="M68 82C58 82 52 74 56 65C53 54 64 44 76 48C82 36 102 35 110 47C123 43 136 54 132 66C140 71 137 82 125 82H68Z" fill="#fde68a" fill-opacity="0.34" stroke="#f59e0b" stroke-opacity="0.24" stroke-width="2" />
          <text x="144" y="54" fill="#f59e0b" fill-opacity="0.48" font-size="20" font-weight="800" font-family="Segoe UI, sans-serif">Z</text>
          <text x="160" y="38" fill="#fb7185" fill-opacity="0.46" font-size="15" font-weight="800" font-family="Segoe UI, sans-serif">z</text>
          <text x="172" y="25" fill="#f59e0b" fill-opacity="0.4" font-size="11" font-weight="800" font-family="Segoe UI, sans-serif">z</text>
        </svg>
      </template>
    </div>
  </template>

  <!-- ═══════════════ FLOATING CAPSULE DECOR ═══════════════ -->
  <TownMark v-else-if="place === 'capsule' && skin !== 'obsidian'" :skin="skin" class="sk-decor town-charm" />
  <TownMark v-else-if="place === 'modal-head'" :skin="skin" class="sk-mh-icon" />
  <TownMark v-else-if="place === 'preview'" :skin="skin" class="sk-prev-svg" />
</template>
