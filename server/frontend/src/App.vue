<template>
  <div class="app">
    <header>
      <h1>the <br>roulette</h1>
      
      <!-- Stats Box (mimicking the design) -->
      <div class="header-stats">
        <div class="stat-row">
          <span>bin :</span>
          <span>{{ bins.length }}</span>
        </div>
        <div class="stat-row">
          <span>items:</span>
          <span>{{ items.length }}</span>
        </div>
      </div>
    </header>

    <div class="error" v-if="error">{{ error }}</div>

    <div class="main-content">
      <div v-if="loadingBins || loadingItems" class="loading">Loading data...</div>
      <div v-else-if="bins.length === 0" class="empty">No bins registered</div>
      
      <div v-else class="bins-list">
        <div v-for="bin in bins" :key="bin.bin_id" class="bin-card">
          <div class="bin-header">
            <div class="bin-title">
              <h2>bin #{{ bin.bin_id }}</h2>
            </div>
            <!-- Location removed or hidden as per image, keeping if needed in data but hidden in minimal UI -->
          </div>
          
          <div class="bin-items-container">
            <!-- 'Items' title hidden via CSS -->
            <div v-if="getItemsInBin(bin.bin_id).length === 0" class="no-items">
              No items in this bin.
            </div>
            <div v-else class="items-row" :class="{ 'items-row-mobile': isMobile }">
              <button
                v-if="!isMobile"
                class="action-button"
                :disabled="getCurrentPage(bin.bin_id) === 0"
                @click="prevPage(bin.bin_id)"
              >
                <span>&larr;</span>
              </button>

              <div class="items-grid" :class="{ 'items-grid-mobile': isMobile }">
              <div 
                v-for="(item, index) in getVisibleItems(bin.bin_id)" 
                :key="index" 
                class="item-card"
                @click="openItemModal(item)"
              >
                <div class="item-image">
                  <img v-if="item.image" :src="getImageSrc(item.image)" :alt="item.item_name" />
                  <div v-else class="no-image">No Image</div>
                </div>
                <div class="item-details">
                  <div class="item-header-row">
                    <h4>{{ item.item_name }}</h4>
                  </div>
                   <span class="slot-badge">{{ item.bin_slot }}</span>
                </div>
              </div>

                </div>

                <button
                  v-if="!isMobile"
                  class="action-button"
                  :disabled="getCurrentPage(bin.bin_id) >= getTotalPages(bin.bin_id) - 1"
                  @click="nextPage(bin.bin_id)"
                >
                  <span>&rarr;</span>
                </button>
            </div>
          </div>
        </div>
      </div>
    </div>

    <!-- Modal Overlay -->
    <div v-if="selectedItem" class="modal-overlay" @click.self="closeItemModal">
      <div class="modal-content">
        <button class="close-btn" @click="closeItemModal">&times;</button>
        
        <div class="modal-layout">
          <div class="modal-left">
            <div class="modal-image-full" v-if="selectedItem.image">
               <img :src="getImageSrc(selectedItem.image)" :alt="selectedItem.item_name" />
            </div>
            <div v-else class="no-image-placeholder">No Image Available</div>
          </div>

          <div class="modal-right">
            <div class="modal-header">
              <h2>{{ selectedItem.item_name }}</h2>
              <div class="modal-meta">
                <span class="badge">Bin: {{ selectedItem.bin_id }}</span>
                <span class="badge">Slot: {{ selectedItem.bin_slot }}</span>
              </div>
            </div>

            <div class="modal-info">
              <div class="info-group">
                <h3>Condition</h3>
                <p>{{ selectedItem.item_condition }}</p>
              </div>
              
              <div class="info-group">
                <h3>Use Cases</h3>
                <p>{{ selectedItem.item_use_cases }}</p>
              </div>
            </div>
          </div>
        </div>
      </div>
    </div>
  </div>
</template>

<script setup>
import { ref, computed, onMounted, onBeforeUnmount } from 'vue'

const API_BASE = window.location.origin
console.log('App version: 2.0 (Fixed images)')

const getImageSrc = (image) => {
  if (!image) return ''
  // If it starts with data: (base64) or http (url) or / (relative path), use as is
  if (image.startsWith('data:') || image.startsWith('http') || image.startsWith('/')) {
    return image
  }
  // Detect JPEG
  const mime = image.substring(0, 5).includes('9j') ? 'image/jpeg' : 'image/png'
  return `data:${mime};base64,${image}`
}

const bins = ref([])
const items = ref([])
const loadingBins = ref(false)
const loadingItems = ref(false)
const error = ref('')
const selectedItem = ref(null)
const currentPageByBin = ref({})
const windowWidth = ref(typeof window !== 'undefined' ? window.innerWidth : 1024)

const isMobile = computed(() => windowWidth.value <= 768)

const cardsPerPage = computed(() => {
  if (windowWidth.value >= 1650) return 4
  if (windowWidth.value >= 1250) return 3
  if (windowWidth.value >= 900) return 2
  return 1
})

const fetchBins = async () => {
  loadingBins.value = true
  error.value = ''
  try {
    const response = await fetch(`${API_BASE}/list_bin`)
    if (!response.ok) throw new Error('Failed to fetch bins')
    bins.value = await response.json()
  } catch (err) {
    error.value = `Error loading bins: ${err.message}`
    console.error(err)
  } finally {
    loadingBins.value = false
  }
}

const fetchItems = async () => {
  loadingItems.value = true
  error.value = ''
  try {
    const response = await fetch(`${API_BASE}/list`)
    if (!response.ok) throw new Error('Failed to fetch items')
    items.value = await response.json()
  } catch (err) {
    error.value = `Error loading items: ${err.message}`
    console.error(err)
  } finally {
    loadingItems.value = false
  }
}

const getItemsInBin = (binId) => {
  return items.value.filter(item => item.bin_id === binId)
}

const getTotalPages = (binId) => {
  if (isMobile.value) return 1
  const totalItems = getItemsInBin(binId).length
  return Math.max(1, Math.ceil(totalItems / cardsPerPage.value))
}

const getCurrentPage = (binId) => {
  if (currentPageByBin.value[binId] === undefined) {
    currentPageByBin.value[binId] = 0
  }

  const maxPage = getTotalPages(binId) - 1
  if (currentPageByBin.value[binId] > maxPage) {
    currentPageByBin.value[binId] = maxPage
  }
  if (currentPageByBin.value[binId] < 0) {
    currentPageByBin.value[binId] = 0
  }

  return currentPageByBin.value[binId]
}

const getVisibleItems = (binId) => {
  const allItems = getItemsInBin(binId)
  if (isMobile.value) return allItems

  const currentPage = getCurrentPage(binId)
  const start = currentPage * cardsPerPage.value
  const end = start + cardsPerPage.value
  return allItems.slice(start, end)
}

const nextPage = (binId) => {
  const currentPage = getCurrentPage(binId)
  const maxPage = getTotalPages(binId) - 1
  if (currentPage < maxPage) {
    currentPageByBin.value[binId] = currentPage + 1
  }
}

const prevPage = (binId) => {
  const currentPage = getCurrentPage(binId)
  if (currentPage > 0) {
    currentPageByBin.value[binId] = currentPage - 1
  }
}

const clampAllPages = () => {
  bins.value.forEach(bin => {
    getCurrentPage(bin.bin_id)
  })
}

const handleResize = () => {
  windowWidth.value = window.innerWidth
  clampAllPages()
}

const openItemModal = (item) => {
  selectedItem.value = item
}

const closeItemModal = () => {
  selectedItem.value = null
}

onMounted(() => {
  fetchBins()
  fetchItems()
  window.addEventListener('resize', handleResize)
})

onBeforeUnmount(() => {
  window.removeEventListener('resize', handleResize)
})
</script>

<style>
@font-face {
  font-family: 'OCRAEXT';
  src: url('./assets/OCRAEXT.TTF') format('truetype');
  font-weight: normal;
  font-style: normal;
}

/* Base reset to ensure font applies everywhere */
body, button, input, textarea, h1, h2, h3, h4, h5, h6, p, span, div {
  font-family: 'OCRAEXT', monospace;
}
</style>

<style scoped>
/* Main Variables */
:root {
  --primary-green: #68AF3F;
  --secondary-blue: #3F68AF;
  --complementary-yellow: #A0AF3F;
  --neutral-gray: #7F7F7F;
  --bg-gray: #7F7F7F; /* As per image content area */
}

.app {
  min-height: 100vh;
  background-color: #7F7F7F; /* Neutral Gray Background */
  font-family: 'OCRAEXT', monospace; 
  color: #fff;
  display: flex;
  flex-direction: column;
  padding: 0;
}

header {
  background-color: #68AF3F; /* Primary Green */
  padding: 40px 60px;
  position: relative;
  min-height: 200px;
  display: flex;
  align-items: flex-end;
  border-bottom: none;
  margin-bottom: 0;
}

h1 {
  margin: 0;
  font-size: 4rem;
  font-weight: 700;
  color: white;
  line-height: 1.1;
  text-transform: lowercase;
}

h1::after {
  content: "_";
}

/* Stats Box */
.header-stats {
  position: absolute;
  bottom: 20px;
  right: 60px;
  background-color: #A0AF3F; /* Complementary */
  padding: 15px 25px;
  box-shadow: 10px 10px 0px rgba(0,0,0,0.2); 
  /* The shadow in image is gray, but on green bg it might be darker */
  color: white;
  min-width: 150px;
}

.stat-row {
  display: flex;
  justify-content: space-between;
  text-transform: lowercase;
  font-size: 1.2rem;
  font-weight: bold;
  margin-bottom: 5px;
}

.stat-row:last-child {
  margin-bottom: 0;
}

.error {
  background: #ff4444;
  color: white;
  padding: 15px;
  margin: 20px;
  text-align: center;
  font-weight: bold;
}

.main-content {
  max-width: 100%;
  margin: 0;
  padding: 40px 60px;
  background-color: #7F7F7F;
}

.loading, .empty {
  text-align: center;
  color: white;
  padding: 40px;
  font-size: 1.5rem;
}

.bins-list {
  display: flex;
  flex-direction: column;
  gap: 60px;
}

.bin-card {
  background: transparent;
  border: none;
  border-radius: 0;
  padding: 0;
  box-shadow: none;
}

.bin-header {
  border-bottom: 1px dashed white;
  margin-bottom: 20px;
  padding-bottom: 5px;
  display: flex;
  align-items: baseline;
  justify-content: flex-start;
  gap: 20px;
  color: white;
}

.bin-title h2 {
  margin: 0;
  font-size: 1.5rem;
  font-family: 'OCRAEXT', monospace;
}

.bin-title h2::before {
  content: "$ ";
}

.bin-id {
  display: none; /* Hidden based on new design preferences or adapted */
}
/* Re-enable bin-id if needed but styled differently */

.location {
  color: #ddd;
  font-style: normal;
}

.bin-items-container h3 {
  display: none; /* Hide 'Items' header */
}

.items-row {
  display: flex;
  align-items: center;
  gap: 16px;
}

.items-grid {
  display: flex;
  flex-wrap: nowrap;
  gap: 20px;
  overflow: hidden;
  padding-bottom: 20px;
  align-items: center;
}

.item-card {
  flex: 0 0 280px; /* Fixed width like a card */
  height: 180px;
  border: none;
  border-radius: 0;
  background: transparent;
  display: flex; 
  cursor: pointer;
  transition: transform 0.2s;
  overflow: visible; /* For shadow */
}

.item-card:hover {
  transform: translateY(-5px);
  box-shadow: none;
}

.item-image {
  flex: 1; /* Left half */
  width: 50%;
  height: 100%;
  background: white;
  display: flex;
  align-items: center;
  justify-content: center;
}

.item-image img {
  width: 100%;
  height: 100%;
  object-fit: cover;
}

.no-image {
  color: #ccc;
}

.item-details {
  flex: 1; /* Right half */
  width: 50%;
  background-color: #3F68AF; /* Secondary Blue */
  color: white;
  padding: 15px;
  position: relative;
  display: flex;
  flex-direction: column;
}

.item-header-row {
  display: block;
  margin-bottom: 5px;
}

.item-header-row h4 {
  font-size: 1rem;
  font-weight: 700;
  margin-bottom: 5px;
  white-space: normal;
  line-height: 1.1;
  max-height: 4.4em; /* Show roughly 4 lines max */
  overflow: hidden;
}

.slot-badge {
  position: absolute;
  bottom: 10px;
  right: 15px;
  background: transparent;
  color: white;
  font-size: 1rem;
  font-weight: bold;
}
.slot-badge::before {
  content: "#";
}
/* Hide 'Slot:' text, only show number/value or styling */

.condition.truncated {
  display: none; /* Hide condition in card view based on image simplicity */
}

/* Arrow Button / Next Action */
.action-button {
  width: 60px;
  height: 110px;
  background-color: #A0AF3F; /* Complementary */
  color: white;
  display: flex;
  align-items: center;
  justify-content: center;
  font-size: 2rem;
  cursor: pointer;
  box-shadow: 10px 10px 0px rgba(0,0,0,0.2);
  border: none;
  margin: 0;
  flex-shrink: 0;
}

.action-button:disabled {
  opacity: 0.45;
  cursor: default;
}

/* Modal Styles Redesign */
.modal-overlay {
  position: fixed;
  top: 0;
  left: 0;
  width: 100%;
  height: 100%;
  z-index: 1000;
  display: flex;
  align-items: center;
  justify-content: center;
  padding: 16px;
  background: rgba(0, 0, 0, 0.8);
  backdrop-filter: blur(2px);
}

.modal-content {
  background: #7F7F7F;
  border-radius: 0;
  box-shadow: 20px 20px 0px rgba(0,0,0,0.5);
  width: min(760px, 92vw);
  height: min(460px, 82vh);
  max-height: 82vh;
  border: 2px solid white;
  position: relative;
  overflow: hidden;
}

.modal-layout {
  display: flex;
  height: 100%;
}

.modal-left {
  background: white;
  flex: 0 0 64%;
  min-width: 0;
  overflow: hidden;
}

.modal-right {
  background: #3F68AF; /* Secondary Blue */
  color: white;
  flex: 0 0 36%;
  min-width: 0;
  padding: 24px;
  overflow-y: auto;
}

.modal-right::-webkit-scrollbar {
  display: none;
}

.modal-right {
  scrollbar-width: none;
  -ms-overflow-style: none;
}

.modal-image-full {
  width: 100%;
  height: 100%;
}

.modal-image-full img {
  width: 100%;
  height: 100%;
  object-fit: cover;
}

.close-btn {
  position: absolute;
  background: #A0AF3F;
  color: white;
  border-radius: 0;
  top: -20px;
  right: -20px;
  box-shadow: 5px 5px 0px rgba(0,0,0,0.3);
  opacity: 1;
}

.close-btn:hover {
  background: #8e9e2e;
}

.modal-header {
  border-bottom: 2px dashed rgba(255,255,255,0.3);
  margin-bottom: 14px;
  padding-bottom: 10px;
}

.modal-header h2 {
  font-family: 'OCRAEXT', monospace;
  font-size: 2rem;
}

.badge {
  background: #A0AF3F;
  color: white;
  border-radius: 0;
  font-family: 'OCRAEXT', monospace;
  padding: 2px 8px;
  font-size: 0.82rem;
}

.modal-meta {
  display: flex;
  gap: 8px;
  flex-wrap: wrap;
}

.info-group h3 {
  color: #A0AF3F; /* Complementary */
  margin: 0 0 6px 0;
  font-size: 0.92rem;
}

.info-group p {
  color: #eee;
  font-family: 'OCRAEXT', monospace;
  margin: 0;
  font-size: 0.86rem;
  line-height: 1.35;
  word-break: break-word;
}

.info-group {
  margin-bottom: 12px;
}

@media (max-width: 768px) {
  header {
    padding: 20px;
  }
  h1 { font-size: 2.5rem; }
  .header-stats {
    position: relative;
    right: auto;
    bottom: auto;
    margin-top: 20px;
    display: inline-block;
  }

  .items-row {
    display: block;
  }

  .items-grid {
    display: flex;
    flex-direction: column;
    align-items: stretch;
    gap: 14px;
    overflow: visible;
    padding-bottom: 0;
  }

  .item-card {
    width: 100%;
    max-width: 100%;
  }

  .modal-content {
    width: 100%;
    height: min(620px, 90vh);
    max-height: 90vh;
  }

  .modal-overlay {
    padding: 28px;
  }

  .modal-layout {
    flex-direction: column;
  }

  .modal-left {
    flex: 0 0 62%;
    min-height: 220px;
  }

  .modal-right {
    flex: 1;
    padding: 16px;
  }
}
</style>
