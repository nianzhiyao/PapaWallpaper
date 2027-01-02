<script setup>
defineProps({ skin: { type: String, required: true } })
</script>

<template>
  <svg class="town-mark" viewBox="0 0 40 40" fill="none" stroke-width="1.7" stroke-linejoin="round" stroke-linecap="round" aria-hidden="true" focusable="false">
    <!-- Midnight ticket with a crescent cutout -->
    <g v-if="skin === 'obsidian'" transform="rotate(-14 20 20)" stroke="#24314b">
      <path fill="#c6d6f2" d="M4 10h32v7a3 3 0 0 0 0 6v7H4v-7a3 3 0 0 0 0-6z"/>
      <path d="M27 12v16" stroke-dasharray="2 3"/>
      <path d="M18 13a7 7 0 1 0 5 10 7 7 0 0 1-5-10" fill="#344262"/>
      <path d="M21 13l1.3 3.2L25 17l-2.7 1.3L21 21l-1-2.7-3-1.3 3-.8z" stroke="none" fill="#fff5ce"/>
    </g>
    <!-- Peach soda -->
    <g v-else-if="skin === 'pop3d'" stroke="#703544">
      <path d="M21 19l6-15h6" stroke-width="3.6"/><path d="M21 19l6-15h6" stroke="#ffaaa0" stroke-width="1.2"/>
      <path d="M8 13h21l-3 20q-7 3-15 0z" fill="#fff9df"/>
      <path d="M9 19q5-3 10 0t9-1l-2 15q-7 3-15 0z" fill="#ff857e"/>
      <path d="M12 20l1.5 9" stroke="#ffdbd3" stroke-width="2.8"/>
      <circle cx="29" cy="25" r="6" fill="#ffb2ac"/><path fill="#86c693" d="M28 19q-1-5 6-5-1 5-6 5z"/>
      <circle cx="12" cy="7" r="2.4" fill="#ffd258"/><circle cx="19" cy="4" r="1" fill="#ff796c"/>
    </g>
    <g v-else-if="skin === 'cyber'" stroke="#79ecff">
      <path d="M5 16V9l5-4h6M24 5h6l5 4v7M35 24v6l-5 5h-6M16 35h-6l-5-5v-6" stroke-width="2.5"/>
      <path d="M10 19l6-7 13-1 1 10-7 8-12-2z" fill="#133547"/>
      <path d="M16 24l5-8 5-1-3 9-7 1z" fill="#00ddf0"/><circle cx="30" cy="9" r="3" fill="#ffc165" stroke="#441f15"/>
    </g>
    <g v-else-if="skin === 'kabutack'" stroke="#6e2136">
      <path d="M20 3Q14 8 5 8l2 14q2 8 13 15 12-7 13-15l2-14Q26 8 20 3z" fill="#edf1fc"/>
      <path d="M20 8l10 4-1.5 9q-1 6-8.5 11-8-5-9-11l-1-9z" fill="#e23849"/>
      <path d="M20 12q5 4 3 8l3-2q2 7-6 10-7-1-6-8l3 2q-1-4 3-10" fill="#ffd876" stroke="#a32727" stroke-width="1.1"/>
    </g>
    <g v-else-if="skin === 'orange'" stroke="#8e4218">
      <path d="M20 12Q22 8 18 5"/><path d="M20 11Q21 2 33 5q-3 8-13 6Z" fill="#94d365"/>
      <path d="M20 12C2 6 1 36 20 35c18 1 19-28 0-23Z" fill="#ff932c"/>
      <path d="M10 21q1-5 5-5" stroke="#fff6bd" stroke-width="3.3"/>
      <path d="M23 30q5-1 6-5" stroke="#d85912" stroke-width="3"/><path d="M23 25h.5m-3 3h.5" stroke="#ffc754"/>
    </g>
    <g v-else-if="skin === 'aurora'" stroke="#443376">
      <path d="M8 14l7-7h12l7 8-5 12-11 9L5 21z" fill="#dfddff"/>
      <path d="M8 14l11 3 8-10 7 8-8 6-8 15L5 21z" fill="#94eee8"/>
      <path d="M8 14l11 3-1 19-9-12z" fill="#b29cfe"/><path d="M26 21l8-6-5 12-11 9z" fill="#888ae3"/>
      <path d="M8 2l2 5 5 2-5 2-2 5-2-5-5-2 5-2z" fill="#fff7ce" stroke="#8661a4" stroke-width="1"/>
    </g>
    <g v-else-if="skin === 'stitch'" stroke="#24467e">
      <path d="M19 8q2-5 5 0l2 6 7 2q5 1 1 5l-6 5 .3 7q0 4-4 2l-6-4-7 1q-5 1-3-4l3-6-4-7q-2-4 3-4l6 1z" fill="#ffdf81"/>
      <path d="M4 25l8-5 7 6 11-4 6 6-4 6-11 3-14-5z" fill="#83baff"/>
      <path d="M7 26l6-2 6 6 11-4 4 3" stroke="#e7fcff" stroke-width="2.2"/>
      <path d="M10 7L8 4M30 10l4-4" stroke="#f1fcff" stroke-width="2.2"/>
    </g>
    <g v-else-if="skin === 'doraemon'" transform="rotate(-9 20 20)" stroke="#145475">
      <path d="M4 14l16-10 16 10v17H4z" fill="#83cbff"/>
      <path d="M9 22V10h22v12" fill="#fff7e8"/><path d="M13 14h11m-11 3h7" stroke="#95c1d9"/>
      <path d="M4 14l16 10 16-10v18H4z" fill="#48b4ef"/><path d="M4 32l12-10m20 10L24 22"/>
      <path fill="#fd7983" d="M20 29c-12-6-4-13 0-8 4-5 12 2 0 8z" stroke="#994661"/>
    </g>
    <g v-else-if="skin === 'pleasant'" stroke="#24628d">
      <path d="M20 2v8m0 14v10"/><path d="M16 26l7 2-2 10-7-3z" fill="#73d0ee"/>
      <path d="M8 21C7 2 33 2 32 21l-2 3H10z" fill="#d5f4ff"/>
      <ellipse cx="20" cy="22" rx="12" ry="3.4" fill="#87cbea"/><circle cx="20" cy="24" r="3" fill="#ffd578"/>
      <path d="M13 15q0-3 4-5" stroke="#fff" stroke-width="3"/><path d="M32 4v7m-3-3h6M5 26v6m-3-3h6"/>
    </g>
    <g v-else-if="skin === 'lazy'" stroke="#803b40">
      <path d="M8 12Q-1 22 17 35q3 2 7-1c14-10 11-29-4-23q-6-3-12 1Z" fill="#ff7a79"/>
      <path d="M14 10Q9 7 12 4q6 0 8 5 1-5 8-6 1 4-2 7l6 3q-5 4-10 1l-3 5-3-5q-5 3-9-1z" fill="#80bd68" stroke="#476839" stroke-width="1.4"/>
      <path d="M12 19l1 2m6 2v2m6-6-1 2m-1 7-1 1" stroke="#ffecc0" stroke-width="2.4"/>
      <path d="M29 2q-1 6 6 7-3 3-6 1-4-4 0-8z" fill="#fff2b1" stroke-width="1.3"/>
    </g>
    <g v-else-if="skin === 'flight'" stroke="#773e62" transform="rotate(-14 20 20)">
      <path d="M4 22L35 6 22 35l-5-10z" fill="#fff4ec"/><path d="M17 25L35 6 13 23v8z" fill="#ff96bc"/>
      <path d="M3 30h5m-4 4h9" stroke="#ffe1e9" stroke-width="2"/>
    </g>
    <g v-else-if="skin === 'shafa'" transform="rotate(-14 20 20)" fill="#f6ac57" stroke="#853812">
      <ellipse cx="7" cy="17" rx="3.65" ry="5.2" transform="rotate(-23 7 17)" />
      <ellipse cx="15" cy="10" rx="4" ry="5.6" />
      <ellipse cx="25" cy="10" rx="4" ry="5.6" />
      <ellipse cx="33" cy="17" rx="3.65" ry="5.2" transform="rotate(23 33 17)" />
      <path d="M9 27Q15 17 20 17T31 27C36 36 27 37 22 35Q20 34 18 35C13 37 4 36 9 27Z"/>
      <path fill="#fffbeb" stroke="none" d="M20 31C9 24 19 21 20 25C21 21 31 24 20 31Z"/>
    </g>
    <g v-else stroke="#3a765f">
      <path d="M20 35v-9Q4 28 5 14q14 0 15 11 1-12 15-11 0 12-15 12" fill="#bde8a3"/>
      <path d="M20 19Q11 8 20 3q9 6 0 16" fill="#ffd3a4"/>
    </g>
  </svg>
</template>

