FROM python:3.13-slim

WORKDIR /app

COPY app.py messages.py planner.py index.html okno.html widget.html scene.js okno-window.js okno-draw.js icon.png okno.jso[n] okno.ap[k] ./

RUN mkdir -p /data && chown 1000:1000 /data

USER 1000:1000

ENV PYTHONUNBUFFERED=1

EXPOSE 8788 8789

CMD ["python", "app.py"]
