<script setup>
import { computed } from 'vue'
import { SearchOutline, CloseOutline } from '@vicons/ionicons5'
const props=defineProps({
 modelValue:{type:String,default:''},placeholder:{type:String,default:''},focused:Boolean,
 history:{type:Array,default:()=>[]},tags:{type:Array,default:()=>[]}
})
const emit=defineEmits(['update:modelValue','focus','blur','input','clear','clear-history','pick-tag'])
const query=computed({get:()=>props.modelValue,set:v=>emit('update:modelValue',v)})
</script>
<template>
  <div class="search" data-gallery-search>
    <SearchOutline class="ico" />
    <input v-model="query" :placeholder="placeholder" @focus="emit('focus')" @blur="emit('blur')" @input="emit('input')"/>
    <button v-if="query" class="search-clear" title="清空搜索" @click="emit('clear')"><CloseOutline class="ico" /></button>
    <kbd>Ctrl K</kbd>
    <div v-if="focused && !query.trim()" class="search-hot" @mousedown.prevent>
      <template v-if="history.length">
        <div class="search-hot-lbl" style="display:flex;justify-content:space-between;align-items:center">
          <span>最近搜索</span>
          <button class="search-hist-clear" @click="emit('clear-history')">清空</button>
        </div>
        <div class="search-hot-tags" style="margin-bottom:8px">
          <button v-for="h in history" :key="'h-' + h" class="search-hot-tag" @click="emit('pick-tag',h)">{{ h }}</button>
        </div>
      </template>
      <div class="search-hot-lbl">热门直达标签</div>
      <div class="search-hot-tags">
        <button v-for="tag in tags" :key="tag" class="search-hot-tag" @click="emit('pick-tag',tag)">{{ tag }}</button>
      </div>
    </div>
  </div>
</template>
