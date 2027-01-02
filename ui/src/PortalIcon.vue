<script setup>
defineProps({name:String})
</script>
<template>
  <svg aria-hidden="true" viewBox="0 0 40 40" fill="none" xmlns="http://www.w3.org/2000/svg">
    <g v-if="name === 'website'">
      <circle cx="19" cy="21" r="14" fill="#cbeeff" stroke="#216aa7" stroke-width="2.4"/>
      <path d="M5 21h28M19 7c-8 5-8 23 0 28 8-5 8-23 0-28Z" stroke="#216aa7" stroke-width="2.1" fill="none"/>
      <path d="M24 16 35 5M25 5h10v10" fill="none" stroke="#fff9ed" stroke-width="6.5" stroke-linecap="round" stroke-linejoin="round"/>
      <path d="M24 16 35 5M25 5h10v10" fill="none" stroke="#098ea5" stroke-width="3.3" stroke-linecap="round" stroke-linejoin="round"/>
    </g>
    <g v-if="name === 'group'">
      <g stroke="#634fac" stroke-linejoin="round" stroke-linecap="round" stroke-width="2.2">
      <path d="M20 11q15-2 16 10 1 6-4 9l1 5-7-3q-9 1-12-7" fill="#b9abef"/>
      <path d="M17 6C1 6 0 21 8 25l-1 6 8-4c19 2 21-21 2-21Z" fill="#eee8ff"/>
      <path d="M11 15v1m11-1v1m-9 4q4 4 7 0" fill="none"/>
      </g>
    </g>
    <g v-if="name === 'support'">
      <g stroke-linejoin="round" stroke-linecap="round">
      <path d="M23 12l5-10h4l-5 10" fill="#e99775" stroke="#ae503c" stroke-width="1.9"/>
      <path d="M8 13h24l-3 20q-.3 3-3.6 3H14q-2.6 0-3-3Z" fill="#fff9e7" stroke="#ad4d43" stroke-width="2.25"/>
      <path d="m10.3 18 19.4-1-2.3 15.5q-.1 1.8-2.5 1.8H15q-2.1 0-2.4-1.8Z" fill="#ffc278"/>
      <g fill="#733628">
      <circle cx="16" cy="30" r="1.9"/>
      <circle cx="21" cy="32" r="1.8"/>
      <circle cx="25.4" cy="29" r="1.7"/>
      </g>
      <rect x="5.6" y="9" rx="2.7" width="28.8" height="5.4" fill="#ffded0" stroke="#ad4d43" stroke-width="2.1"/>
      <path d="M20 27q-7-5-6-8c1-3 5-3 6-.3 1-2.7 5-2.7 6 .3q1 3-6 8" fill="#ed5269" stroke="#fff7ee" stroke-width="1.6"/>
      </g>
    </g>
  </svg>
</template>
