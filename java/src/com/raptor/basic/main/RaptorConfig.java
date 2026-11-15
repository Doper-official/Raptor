package com.raptor.basic.main;

public final class RaptorConfig {

    private String title = "default title";
    private int width = 1280;
    private int height = 720;
    private boolean fullscreen = false;
    private boolean vSync = true;

    public RaptorConfig title(String title) {
        if(title == null || title.isBlank()){
            throw new NullPointerException("title cannot be null");
        }
        this.title = title;
        return this;
    }

    public RaptorConfig size(int width, int height) {
        if(width <= 0 || height <= 0){
            throw new IllegalArgumentException("width or height cannot be negative");
        }
        this.width = width;
        this.height = height;
        return this;
    }

    public RaptorConfig fullscreen(boolean fullscreen) {
        this.fullscreen = fullscreen;
        return this;
    }

    public RaptorConfig vSync(boolean vSync) {
        this.vSync = vSync;
        return this;
    }

    public String getTitle() { return this.title; }
    public int getWidth() { return this.width; }
    public int getHeight() { return this.height; }
    public boolean isFullscreen() { return this.fullscreen; }
    public boolean isVSync() { return this.vSync; }
}
